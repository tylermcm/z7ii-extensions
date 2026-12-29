/* SPDX-License-Identifier: MIT */
#include "card_read.h"

/* Alternate two generations. The most recent verified file is never the
 * write target. Keep 2048 entries free in RAM for the current session. */
enum { INDEX_V1=0x31545342u, INDEX_V2=0x32545342u, INDEX_MAGIC=0x33545342u, INDEX_MISSING=0x043a0084u };
struct burst_index_v2 {
    struct burst_record record;
    struct burst_file_identity files[2];
};
struct burst_index_entry {
    struct burst_index_v2 shot;
    u32 peer;
};
enum { INDEX_WORDS=sizeof(struct burst_index_entry)/sizeof(u32) };
struct burst_index {
    u32 magic,generation,count,hash;
    union {
        struct burst_record legacy[HISTORY];
        struct burst_index_v2 v2[HISTORY];
        struct burst_index_entry entries[HISTORY];
        u32 words[HISTORY*INDEX_WORDS];
    };
};
struct index_buffer {
    _Alignas(64) struct burst_index data;
    unsigned char eof;
};
static struct index_buffer buffers[2];
static u32 active_bank,worker_state;
static char index_path[2][Z72_SETTINGS_PATH_BYTES];

static u32 entry_words(const struct burst_index *data)
{
    if (data->magic==INDEX_V1) return sizeof(struct burst_record)/sizeof(u32);
    if (data->magic==INDEX_V2) return sizeof(struct burst_index_v2)/sizeof(u32);
    return INDEX_WORDS;
}

static struct burst_record index_record(const struct burst_index *data,u32 i)
{
    if (data->magic==INDEX_V1) return data->legacy[i];
    if (data->magic==INDEX_V2) return data->v2[i].record;
    return data->entries[i].shot.record;
}

static u32 checksum(const struct burst_index *data)
{
    u32 hash=2166136261u;
    hash=(hash^data->generation)*16777619u;
    hash=(hash^data->count)*16777619u;
    u32 words=data->count*entry_words(data);
    for (u32 i=0;i<words;++i) hash=(hash^data->words[i])*16777619u;
    return hash;
}

static int valid_index(const struct burst_index *data,u32 bytes)
{
    if ((data->magic!=INDEX_MAGIC && data->magic!=INDEX_V2 && data->magic!=INDEX_V1) ||
        !data->generation || data->count>HISTORY ||
        bytes!=16+data->count*entry_words(data)*sizeof(u32) || data->hash!=checksum(data)) return 0;
    for (u32 i=0;i<data->count;++i) {
        struct burst_record record=index_record(data,i);
        u32 key=record.key,batch=record.press;
        if (!dcim_card_id(key) || (key&31) || !((key>>5)&0x3fff) || ((key>>5)&0x3fff)>9999 ||
            !batch || batch>HISTORY) return 0;
        u32 peer=data->magic==INDEX_MAGIC ? data->entries[i].peer : 0;
        if (peer>BURST_PEER_CONFLICT && (!dcim_card_id(peer) || (peer&30u) ||
            dcim_id_card(peer)==dcim_id_card(key) || !((peer>>5)&0x3fff) || ((peer>>5)&0x3fff)>9999))
            return 0;
    }
    return 1;
}

/* Return 1 for a valid index, 0 for a missing one and -1 for a read
 * error or an unrelated file. A damaged index has no usable generation. */
static int read_index(const char *path,struct index_buffer *buffer)
{
    struct burst_index *data=&buffer->data;
    data->generation=0;
    u32 file[10]={0};
    Z72_CARD_CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 status=Z72_CARD_CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (status!=FS_OK) return status==INDEX_MISSING ? 0 : -1;
    u32 bytes=file[6];
    int ok=!file[7] && bytes>=4 && bytes<=sizeof(*data) &&
        card_read(file,buffer,sizeof(*buffer),bytes,1);
    if (!card_close(file) || !ok ||
        (data->magic!=INDEX_MAGIC && data->magic!=INDEX_V2 && data->magic!=INDEX_V1)) {
        data->generation=0;
        return -1;
    }
    if (bytes>=16 && valid_index(data,bytes)) return 1;
    data->generation=0;
    return -2;
}

static void load_index(void)
{
    if (!extension_settings_module_drive()) return;
    extension_settings_path(index_path[0],"BURST","IDX");
    extension_settings_path(index_path[1],"BURST","BAK");
    for (u32 i=0;i<2;++i) read_index(index_path[i],&buffers[i]);
    active_bank=buffers[1].data.generation>=buffers[0].data.generation;
    const struct burst_index *data=&buffers[active_bank].data;
    if (!data->generation) return;
    for (u32 i=0;i<data->count;++i) {
        notices[i]=index_record(data,i);
        if (data->magic!=INDEX_V1) {
            const struct burst_index_v2 *shot=data->magic==INDEX_V2 ? &data->v2[i] : &data->entries[i].shot;
            for (u32 type=0;type<2;++type) capture_files[i][type]=shot->files[type];
        }
        if (data->magic==INDEX_MAGIC) capture_peer[i]=data->entries[i].peer;
        confirmed[i]=BURST_CONFIRMED;
        if (press<notices[i].press) press=notices[i].press;
    }
    restored=used=data->count;
}

/* Collect only confirmed registrations. Compact the press numbers so
 * the next boot can continue without reusing a restored batch number. */
static u32 pack_index(struct burst_index *data,u32 generation)
{
    u32 end=LOAD(used);
    if (end>LIMIT) end=LIMIT;
    u32 start=end>HISTORY ? end-HISTORY : 0;
    if (start && LOAD(notices[start-1].key)) {
        u32 partial=notices[start-1].press;
        while (start<end && LOAD(notices[start].key) && notices[start].press==partial) ++start;
    }
    u32 count=0,last=0,batch=0;
    for (u32 i=start;i<end;++i) {
        if (LOAD(confirmed[i])!=BURST_CONFIRMED) continue;
        u32 current=notices[i].press;
        if (current!=last) { ++batch; last=current; }
        struct burst_index_entry *entry=&data->entries[count++];
        u32 key=notices[i].key,card=dcim_id_card(key);
        entry->shot.record=(struct burst_record){key,batch};
        entry->peer=LOAD(capture_peer[i]);
        for (u32 type=0;type<2;++type) {
            const struct burst_file_identity *saved=&capture_files[i][type];
            u32 time=LOAD(saved->time);
            entry->shot.files[type]=(struct burst_file_identity){0};
            if (time && (i<restored || LOAD(capture_generation[i])==LOAD(media_generation[card])))
                entry->shot.files[type]=(struct burst_file_identity){time,saved->size,saved->high};
        }
    }
    data->magic=INDEX_MAGIC;
    data->generation=generation;
    data->count=count;
    data->hash=checksum(data);
    return 16+count*sizeof(struct burst_index_entry);
}

static int open_temp(char *path)
{
    char *digits=extension_settings_path(path,"BURST000","TMP")+5;
    for (u32 i=0;i<1000;++i) {
        digits[0]='0'+i/100;
        digits[1]='0'+i/10%10;
        digits[2]='0'+i%10;
        u32 file[10]={0};
        Z72_CARD_CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
        u32 status=Z72_CARD_CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
        if (status==INDEX_MISSING) return Z72_CARD_CALL(0x105beb2bu,int,const char *,u32)(path,0);
        if (status!=FS_OK || !card_close(file)) break;
    }
    return -1;
}

static int save_index(void)
{
    char drive=extension_settings_module_drive();
    if (!extension_settings_directory_ready(drive)) return 0;
    u32 active=LOAD(active_bank),bank=active^1u;
    u32 generation=buffers[active].data.generation+1;
    int old=read_index(index_path[bank],&buffers[bank]);
    if (old==-1 || buffers[bank].data.generation>=generation) return 0;
    struct burst_index *data=&buffers[bank].data;
    u32 bytes=pack_index(data,generation),hash=data->hash,actual=0;
    if (z72_photo_powering_off() || LOAD(down)) return 0;
    char temp[Z72_SETTINGS_PATH_BYTES];
    int file=open_temp(temp);
    if (file<0) return 0;
    struct { u32 kind; void *buffer; u32 capacity; } request={1,data,bytes};
    publish(data,sizeof(buffers[bank]));
    u32 status=Z72_CARD_CALL(0x105bea79u,u32,int,void *,u32,u32 *)(file,&request,bytes,&actual);
    u32 closed=Z72_CARD_CALL(0x105be9ddu,u32,int)(file);
    if (status || closed || actual!=bytes || read_index(temp,&buffers[bank])!=1 ||
        data->generation!=generation || data->hash!=hash || z72_photo_powering_off() ||
        (old && Z72_CARD_CALL(0x105beb81u,u32,const char *)(index_path[bank])) ||
        Z72_CARD_CALL(0x105beb5bu,u32,const char *,const char *)(temp,index_path[bank])) {
        Z72_CARD_CALL(0x105beb81u,u32,const char *)(temp);
        return 0;
    }
    STORE(active_bank,bank);
    return 1;
}

static void index_worker(void *unused)
{
    (void)unused;
    u32 observed=0,stable=0,saved=0;
    for (;;) {
        Z72_CARD_CALL(0x103dc539u,void,u32)(250);
        u32 current=LOAD(revision);
        if (current==saved) continue;
        if (current!=observed || LOAD(down) || z72_photo_powering_off() ||
            *(volatile u32 *)0xb18698e8u || *(volatile unsigned char *)0xb1869364u) {
            observed=current;
            stable=0;
            continue;
        }
        if (++stable<3) continue;
        stable=0;
        if (save_index()) saved=current;
        else Z72_CARD_CALL(0x103dc539u,void,u32)(3000);
    }
}

static void start_index_worker(void)
{
    static u32 task[8],descriptor[7];
    if (worker_state || !extension_settings_module_drive()) return;
    const u32 *original=Z72_CARD_CALL(0x103d3dffu,const u32 *,u32)(0x10005);
    u32 address=(u32)original;
    if (!ram(address,sizeof(descriptor)) &&
        ((address&3u) || address<0x10020000u || address>0x12497b78u-sizeof(descriptor))) return;
    for (u32 i=0;i<7;++i) descriptor[i]=original[i];
    descriptor[0]=1;
    descriptor[2]=8192;
    descriptor[6]&=0xffff;
    Z72_CARD_CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task,index_worker,descriptor);
    worker_state=(int)task[0]>0 && !Z72_CARD_CALL(0x103606dfu,int,void *)(task) ? 1 : 2;
}
