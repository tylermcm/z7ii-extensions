/* SPDX-License-Identifier: MIT */
#include "link.h"
#include "link_platform.h"
#include "import.h"
#include "bank_file.h"
#include "dcim_catalog.h"
#include "dcim_identity.h"
#include "delete_hooks.h"
#include "diagnostics.h"
#include "features.h"
#include "nef_file.h"
#include "../dng_playback/dng_playback.h"

/* Three tasks use the table: playback (the delete observer, which never
 * reads the card or waits long), the merge worker (forget and add) and the
 * link worker (persistence and the linked deletes). */
typedef z72_u32 u32;
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELEASE)

enum {
    LINK_CAPACITY=128, LINK_RING=128, LINK_MAGIC=0x314b4c4du, LINK_MISSING=0x043a0084u,
    LINK_BLOCK=0x10000, LINK_BLOCKS=5, PLAYBACK_TRIES=20,
    LINK_START_MS=2000          /* after power-up, before the worker looks at the cards */
};
_Static_assert(!(LINK_RING&(LINK_RING-1)),"The ring index is masked");
_Static_assert(MERGE_LINK_PATH_SIZE==27,"The record layout is stored on the card");

struct link_record {
    u32 proxy,time,size,high; /* Catalogue identity of the DCIM copy. */
    struct merge_big_file file;
};
enum { LINK_WORDS=sizeof(struct link_record)/sizeof(u32) };
struct link_index {
    u32 magic,generation,count,hash;
    union {
        struct link_record records[LINK_CAPACITY];
        u32 words[LINK_CAPACITY*LINK_WORDS];
    };
};
struct link_buffer {
    _Alignas(64) struct link_index data;
    unsigned char eof;
};
/* One matched delete: from before() to after(), then in the ring. */
struct link_token { struct link_record record; u32 handle,generation,cascade; };

/* table, ring, changes and owed are guarded by table_lock; the banks and
 * the read buffer by card_lock. */
static struct link_record table[LINK_CAPACITY];
static u32 links,changes,owed; /* owed: bank writes still to make. */
static struct link_token pending,ring[LINK_RING];
static u32 head,tail;
static u32 table_lock,card_lock,ready,busy;
static u32 deleting,delete_count;
static u32 started;
static u32 deleted,kept,dropped;
static struct link_buffer buffers[2];
static u32 active_bank;
static char index_path[2][Z72_SETTINGS_PATH_BYTES];
static struct { _Alignas(64) unsigned char data[LINK_BLOCK+64]; } block;

static int table_try(u32 tries)
{
    while (__atomic_exchange_n(&table_lock,1,__ATOMIC_ACQUIRE)) {
        if (!tries--) return 0;
        link_sleep(1);
    }
    return 1;
}

static void table_wait(void) { while (!table_try(1000)) {} }
static void table_done(void) { STORE(table_lock,0); }
static void card_wait(void) { while (__atomic_exchange_n(&card_lock,1,__ATOMIC_ACQUIRE)) link_sleep(10); }
static void card_done(void) { STORE(card_lock,0); }

/* Exactly X:\Synthesis\PSnnnnnn with a merge output extension. */
static int link_path(const char *path)
{
    static const char directory[]=":\\Synthesis\\PS";
    static const char extensions[][5]={"TIF","NEFX","JPG","DNG"};
    if (path[0]!='A' && path[0]!='B') return 0;
    u32 at=1;
    for (u32 i=0;directory[i];++i,++at) if (path[at]!=directory[i]) return 0;
    for (u32 i=0;i<6;++i,++at) if (path[at]<'0' || path[at]>'9') return 0;
    if (path[at++]!='.') return 0;
    for (u32 e=0;e<sizeof(extensions)/sizeof(*extensions);++e) {
        u32 i=0;
        while (extensions[e][i] && path[at+i]==extensions[e][i]) ++i;
        if (!extensions[e][i] && !path[at+i]) return 1;
    }
    return 0;
}

static int same_path(const char *a,const char *b)
{
    for (u32 i=0;i<MERGE_LINK_PATH_SIZE;++i) {
        if (a[i]!=b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static int same_record(const struct link_record *a,const struct link_record *b)
{
    const u32 *x=(const u32 *)a,*y=(const u32 *)b;
    for (u32 i=0;i<LINK_WORDS;++i) if (x[i]!=y[i]) return 0;
    return 1;
}

/* The big file is on the card of the copy. */
static int valid_record(const struct link_record *record)
{
    return dcim_card_id(record->proxy) && !(record->proxy&31u) && record->time &&
        (record->size || record->high) && link_path(record->file.path) &&
        record->file.path[0]==(char)('A'+dcim_id_card(record->proxy)) && record->file.size && !record->file.high;
}

/* On exFAT the catalogue converts file times to the camera's time zone, so a new zone or
 * summer time moves them by a multiple of 15 minutes. The high half is the time of day in
 * FAT format: hour, minute, two seconds. The card keeps the rest of the identity. */
static int same_time(u32 a,u32 b)
{
    if (((a^b)>>16)&31u) return 0;
    u32 x=(a>>21)&63u,y=(b>>21)&63u;
    while (x>=15) x-=15;
    while (y>=15) y-=15;
    return x==y;
}

/* Photos on two cards can share a DCF number, so a number may have several links. */
static int same_photo(const struct link_record *link,u32 proxy,const struct z72_file_identity *now)
{
    return link->proxy==proxy && same_time(now->time,link->time) &&
        now->size==link->size && now->high==link->high;
}

static u32 find_record(const struct link_record *record)
{
    u32 i=0;
    while (i<links && !same_record(&table[i],record)) ++i;
    return i;
}

/* Keeps the order of age. Table lock held. */
static void remove_link(u32 i)
{
    for (;i+1<links;++i) table[i]=table[i+1];
    --links;
    ++changes;
}

static u32 checksum(const struct link_index *data)
{
    u32 hash=2166136261u;
    hash=(hash^data->generation)*16777619u;
    hash=(hash^data->count)*16777619u;
    u32 words=data->count*LINK_WORDS;
    for (u32 i=0;i<words;++i) hash=(hash^data->words[i])*16777619u;
    return hash;
}

/* Return 1 for a valid index, 0 for a missing one, -1 for a read error or an
 * unrelated file and -2 for a damaged index. Only 1 leaves a generation. */
static int read_bank(const char *path,struct link_buffer *buffer)
{
    struct link_index *data=&buffer->data;
    data->generation=0;
    u32 file[10]={0};
    Z72_CARD_CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 status=Z72_CARD_CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (status!=FS_OK) return status==LINK_MISSING ? 0 : -1;
    u32 bytes=file[6];
    int ok=!file[7] && bytes>=4 && bytes<=sizeof(*data) && card_read(file,buffer,sizeof(*buffer),bytes,1);
    if (!card_close(file) || !ok || data->magic!=LINK_MAGIC) {
        data->generation=0;
        return -1;
    }
    ok=bytes>=16 && data->generation && data->count<=LINK_CAPACITY &&
        bytes==16+data->count*sizeof(struct link_record) && data->hash==checksum(data);
    for (u32 i=0;ok && i<data->count;++i) ok=valid_record(&data->records[i]);
    if (ok) return 1;
    data->generation=0;
    return -2;
}

#include "auto_import.h"

static void load_index(void)
{
    STORE(auto_import,extension_settings_select(&auto_config)==1);
    if (!extension_settings_module_drive()) return;
    extension_settings_path(index_path[0],"MLINK","IDX");
    extension_settings_path(index_path[1],"MLINK","BAK");
    /* An unreadable bank may be the newer one: no links this session. */
    for (u32 i=0;i<2;++i) if (read_bank(index_path[i],&buffers[i])==-1) return;
    active_bank=buffers[1].data.generation>=buffers[0].data.generation;
    const struct link_index *data=&buffers[active_bank].data;
    if (data->generation) {
        for (u32 i=0;i<data->count;++i) table[i]=data->records[i];
        links=data->count;
    }
    STORE(ready,1);
}

/* Write the table over the older bank. Card lock held. */
static int save_index(void)
{
    char drive=extension_settings_module_drive();
    if (!LOAD(ready) || !drive || !extension_settings_directory_ready(drive)) return 0;
    u32 bank=active_bank^1u;
    u32 generation=buffers[active_bank].data.generation+1;
    int old=read_bank(index_path[bank],&buffers[bank]);
    if (old==-1 || buffers[bank].data.generation>=generation) return 0;
    struct link_index *data=&buffers[bank].data;
    table_wait();
    u32 count=links,revision=changes;
    for (u32 i=0;i<count;++i) data->records[i]=table[i];
    table_done();
    data->magic=LINK_MAGIC;
    data->generation=generation;
    data->count=count;
    data->hash=checksum(data);
    u32 hash=data->hash,bytes=16+count*sizeof(struct link_record);
    if (link_powering_off()) return 0;
    char temp[Z72_SETTINGS_PATH_BYTES];
    if (!bank_write_temp(temp,"MLINK000",data,bytes,sizeof(buffers[bank]))) return 0;
    if (read_bank(temp,&buffers[bank])!=1 || data->generation!=generation || data->hash!=hash ||
        link_powering_off() || !bank_commit(temp,index_path[bank],old!=0)) {
        bank_discard(temp);
        buffers[bank].data.generation=0;
        return 0;
    }
    active_bank=bank;
    table_wait();
    if (revision==changes && owed) --owed;
    table_done();
    return 1;
}

/* Make the bank writes that are owed. Card lock not held. */
static int flush_index(void)
{
    card_wait();
    for (u32 i=0;i<4 && LOAD(owed);++i)
        if (!save_index()) break;
    int done=!LOAD(owed);
    card_done();
    return done;
}

/* The photo of a link: present unless the catalogue has nothing at its ID or has another
 * file there (both size and time differ). A rated or rotated photo stays present. */
static int linked_photo(const struct link_record *record)
{
    struct z72_file_identity now;
    int found=z72_file_identity(record->proxy,&now,0);
    if (found!=1) return found;
    return (now.size==record->size && now.high==record->high) || same_time(now.time,record->time);
}

/* Drop the links whose photo and merged file are both certainly absent from the card in
 * their slot, as after a format. Only for a full table: another card may own them. */
static void drop_stale_links(void)
{
    int found=0;
    for (u32 i=0;;) {
        struct link_record record;
        table_wait();
        const int more=i<links;
        if (more) record=table[i];
        table_done();
        if (!more) break;
        ++i;
        if (link_ready_drive(dcim_id_card(record.proxy))!=record.file.path[0] || linked_photo(&record)) continue;
        u32 file[10]={0};
        Z72_CARD_CALL(0x104d3c01u,void,u32 *,const char *)(file,record.file.path);
        const u32 status=Z72_CARD_CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
        if (status==FS_OK) (void)card_close(file);
        if (status!=LINK_MISSING) continue;
        table_wait();
        const u32 at=find_record(&record);
        if (at<links) {
            remove_link(at);
            if (!LOAD(owed)) STORE(owed,1);
            found=1;
        }
        table_done();
        i=0;
    }
    if (found) (void)flush_index();
}

int merge_link_make_room(void)
{
    if (links==LINK_CAPACITY) drop_stale_links();
    return links<LINK_CAPACITY;
}

int merge_link_forget(const char *path)
{
    if (!LOAD(ready)) return 0;
    int found=0;
    for (u32 i=0;;) {
        struct link_record record;
        table_wait();
        while (i<links && !same_path(table[i].file.path,path)) ++i;
        const int more=i<links;
        if (more) record=table[i];
        table_done();
        if (!more) break;
        ++i;
        /* Without its photo here the link belongs to another card, or matches nothing. */
        if (!linked_photo(&record)) continue;
        table_wait();
        const u32 at=find_record(&record);
        if (at<links) { remove_link(at); found=1; }
        table_done();
        i=0;
    }
    table_wait();
    for (u32 i=tail;i!=head;++i) {
        struct link_record *record=&ring[i&(LINK_RING-1)].record;
        if (same_path(record->file.path,path)) record->file.path[0]=0;
    }
    /* Both banks, so that neither can bring the link back. */
    if (found) STORE(owed,2);
    table_done();
    return flush_index();
}

int merge_link_drop(const char *path,u32 proxy_id)
{
    table_wait();
    for (u32 i=links;i--;)
        if (table[i].proxy==proxy_id && same_path(table[i].file.path,path)) {
            remove_link(i);
            STORE(owed,2);
        }
    table_done();
    return flush_index();
}

/* The first block of a merged file that grew, with the header as it was merged. 0: no tail of
 * adopt.c makes it so. */
static int merged_header(u32 *handle,const char *path,u32 size,u32 length)
{
    u32 *words=(u32 *)block.data;
    while (*path!='.') ++path;
    if (length!=LINK_BLOCK || words[0]!=0x002a4949u) return 0;
    if (path[1]=='D') {
        if (words[1]!=MERGE_ROOT_DIRECTORY && !merge_tail_root(words[1],size)) return 0;
        words[1]=MERGE_ROOT_DIRECTORY;
        return 1;
    }
    if (path[1]=='J') return 0;
    u32 *view=words+(path[1]=='T' ? VIEW_TIF : VIEW_NEFX)/4;
    if (view[0]!=VIEW_WORD0) return 1;
    /* The hash tells whether the saved bytes are the right ones, also for a view that an
     * error left half written. */
    const u32 root=dng_playback_view(view);
    static _Alignas(64) u32 saved[16];
    if ((root && !merge_tail_root(root,size)) || !nx_read(handle,merge_tail_base(size)+MERGE_TAIL_SAVED,saved,VIEW_BYTES))
        return 0;
    for (u32 i=0;i<VIEW_BYTES/4;++i) view[i]=saved[i];
    return 1;
}

/* The size and hash of the first `size` bytes of a file, or of all of it when size is 0. A
 * tail that adopt.c appends leaves them unchanged: its new root or view is not counted. */
static int read_identity(const char *path,u32 size,struct merge_big_file *file)
{
    *file=(struct merge_big_file){0};
    if (!link_path(path)) return 0;
    card_wait();
    u32 handle[10];
    int ok=card_open(handle,path);
    if (ok) {
        const u32 bytes=handle[6];
        if (!size) size=bytes;
        ok=!handle[7] && size && size<=bytes;
        u32 hash=2166136261u;
        u32 length=size<LINK_BLOCK ? size : LINK_BLOCK;
        u32 count=size<=LINK_BLOCK ? 1 : LINK_BLOCKS;
        hash=(hash^size)*16777619u;
        /* The header, each quarter and the end. */
        for (u32 n=0;ok && n<count;++n) {
            u32 offset=(size>>2)*n;
            if (offset>size-length) offset=size-length;
            ok=nx_seek(handle,offset) && card_read(handle,block.data,sizeof(block.data),length,0);
            if (!ok) break;
            u32 *words=(u32 *)block.data;
            if (!n && bytes>size && !(ok=merged_header(handle,path,size,length))) break;
            for (u32 i=0;i<length>>2;++i) hash=(hash^words[i])*16777619u;
            for (u32 i=length&~3u;i<length;++i) hash=(hash^block.data[i])*16777619u;
        }
        if (!card_close(handle)) ok=0;
        if (ok) {
            for (u32 i=0;path[i];++i) file->path[i]=path[i];
            file->size=size;
            file->hash=hash;
        }
    }
    card_done();
    return ok;
}

int merge_big_file_identify(const char *path,struct merge_big_file *file)
{
    return read_identity(path,0,file);
}

int merge_big_file_same(const struct merge_big_file *file)
{
    struct merge_big_file now;
    return !file->high && read_identity(file->path,file->size,&now) && now.hash==file->hash;
}

static int add_link(u32 proxy_id,const struct merge_big_file *file,int evict)
{
    if (!LOAD(ready) || !dcim_card_id(proxy_id) || !link_path(file->path)) return 0;
    struct z72_file_identity copy;
    if (z72_file_identity(proxy_id,&copy,0)!=1) return 0;
    struct link_record record={proxy_id,copy.time,copy.size,copy.high,{{0},file->size,file->high,file->hash}};
    for (u32 i=0;file->path[i];++i) record.file.path[i]=file->path[i];
    if (!valid_record(&record)) return 0;
    (void)merge_link_make_room();
    table_wait();
    u32 i;
    for (i=links;i--;) if (same_photo(&table[i],proxy_id,&copy)) remove_link(i);
    if (links==LINK_CAPACITY && !evict) {
        table_done();
        return 0;
    }
    /* The oldest link leaves: its big file simply stays. */
    if (links==LINK_CAPACITY) remove_link(0);
    table[links++]=record;
    ++changes;
    if (!LOAD(owed)) STORE(owed,1);
    table_done();
    /* An imported photo keeps its link in memory when the write fails: the link worker
     * writes it later, and no second photo is made for the file meanwhile. */
    if (flush_index() || !evict) return 1;
    table_wait();
    i=find_record(&record);
    if (i<links) remove_link(i);
    table_done();
    return 0;
}

int merge_link_add(u32 proxy_id,const struct merge_big_file *file) { return add_link(proxy_id,file,1); }
int merge_link_add_new(u32 proxy_id,const struct merge_big_file *file) { return add_link(proxy_id,file,0); }

int merge_link_import_ready(void) { return LOAD(ready) && z72_card_watch_ready(); }

int merge_link_import_blocked(void)
{
    return LOAD(deleting) || LOAD(head)!=LOAD(tail) || LOAD(owed);
}

u32 merge_link_delete_count(void) { return LOAD(delete_count); }
u32 merge_link_finished(void) { return deleted+kept+dropped; }

void merge_link_hold(int held)
{
    STORE(busy,(u32)held);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

int merge_link_probe(void)
{
    if (!LOAD(ready)) return 0;
    table_wait();
    if (!LOAD(owed)) STORE(owed,1);
    table_done();
    return flush_index();
}

int merge_link_busy(void)
{
    /* Pairs with the worker: it raises busy, then looks for a merge. */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return LOAD(busy)!=0;
}

static int same_card(const struct link_token *token)
{
    u32 card=dcim_id_card(token->record.proxy);
    return z72_card_handle(card)==token->handle && z72_card_generation(card)==token->generation;
}

/* Neither physical file of the copy's DCF object is left. */
static int copy_gone(u32 proxy)
{
    struct z72_file_identity now;
    return z72_file_identity(proxy,&now,0)==0 && z72_file_identity(proxy|1u,&now,0)==0;
}

int merge_link_present(const char *path)
{
    int result=0;
    for (u32 i=0;;) {
        struct link_record record;
        table_wait();
        while (i<links && !same_path(table[i].file.path,path)) ++i;
        const int more=i<links;
        if (more) record=table[i];
        table_done();
        if (!more) return result;
        const int found=linked_photo(&record);
        if (found==1) return 1;
        if (found<0) result=-1;
        else if (!result) result=-2;
        ++i;
    }
}

int merge_link_photo(const char *path,u32 *proxy,struct merge_big_file *file)
{
    int matches=0;
    struct link_record record;
    for (u32 i=0;;++i) {
        table_wait();
        while (i<links && !same_path(table[i].file.path,path)) ++i;
        const int more=i<links;
        if (more) record=table[i];
        table_done();
        if (!more) return matches==1;
        struct z72_file_identity now;
        int protected=1;
        if (z72_file_identity(record.proxy,&now,&protected)!=1 || protected ||
            !same_photo(&record,record.proxy,&now)) continue;
        ++matches;
        *proxy=record.proxy;
        *file=record.file;
    }
}

static u32 link_before(u32 id,u32 mode,u32 cascade)
{
    (void)mode;
    /* The importer waits from here until the link is gone or kept (link_after). */
    STORE(deleting,1);
    STORE(delete_count,delete_count+1);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!LOAD(ready) || !z72_card_watch_ready() || !dcim_card_id(id) ||
        !table_try(PLAYBACK_TRIES)) return 0;
    u32 i=0;
    while (i<links && table[i].proxy!=id) ++i;
    const int linked=i<links;
    table_done();
    if (!linked) return 0;
    u32 card=dcim_id_card(id);
    pending.handle=z72_card_handle(card);
    pending.generation=z72_card_generation(card);
    pending.cascade=cascade;
    if (!pending.handle || link_ready_drive(card)!=(char)('A'+card)) return 0;
    struct z72_file_identity now;
    int protected=1;
    if (z72_file_identity(id,&now,&protected)!=1 || protected || !table_try(PLAYBACK_TRIES)) return 0;
    /* Exactly one link must describe this photo. */
    u32 matches=0;
    for (i=0;i<links;++i)
        if (same_photo(&table[i],id,&now)) {
            pending.record=table[i];
            ++matches;
        }
    table_done();
    return matches==1;
}

static void match_after(u32 matched,u32 result)
{
    if (!matched || result || !copy_gone(pending.record.proxy) || !same_card(&pending) ||
        !table_try(PLAYBACK_TRIES)) return;
    /* A new merge may have purged the link meanwhile. */
    u32 i=find_record(&pending.record);
    if (i<links) {
        remove_link(i);
        if (!LOAD(owed)) STORE(owed,1);
        if (pending.cascade) {
            if (head-tail<LINK_RING) {
                ring[head&(LINK_RING-1)]=pending;
                STORE(head,head+1);
            } else ++dropped;
        }
    }
    table_done();
}

static void link_after(u32 matched,u32 result)
{
    match_after(matched,result);
    STORE(deleting,0);
}

/* The only delete of a merged file. */
static int delete_big_file(const struct link_token *token)
{
    const struct merge_big_file *file=&token->record.file;
    u32 card=dcim_id_card(token->record.proxy);
    if (!link_path(file->path) || file->path[0]!=(char)('A'+card) || !same_card(token) ||
        link_ready_drive(card)!=file->path[0] || !copy_gone(token->record.proxy)) return 0;
    if (!merge_big_file_same(file)) return 0;
    if (link_powering_off() || link_merge_active() || !same_card(token)) return 0;
    return !Z72_CARD_CALL(0x105beb81u,u32,const char *)(file->path);
}

static void link_step(void)
{
    if (link_powering_off()) return;
    /* Persist removals first: a delete is never repeated after a reboot. */
    if (LOAD(owed) && !flush_index()) link_sleep(3000);
    if (LOAD(head)==LOAD(tail)) return;
    STORE(busy,1);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!link_merge_active()) {
        table_wait();
        struct link_token token=ring[tail&(LINK_RING-1)];
        STORE(tail,tail+1);
        table_done();
        if (delete_big_file(&token)) ++deleted;
        else ++kept;
    }
    STORE(busy,0);
}

static void link_worker(void *unused)
{
    (void)unused;
    link_sleep(LINK_START_MS);
    for (;;) {
        link_sleep(250);
        link_step();
        merge_import_step();
    }
}

void merge_link_collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"ready",LOAD(ready));
    z72_diagnostics_u32(log,"watch",(u32)z72_card_watch_ready());
    z72_diagnostics_u32(log,"started",started);
    z72_diagnostics_u32(log,"links",links);
    z72_diagnostics_u32(log,"queued",LOAD(head)-LOAD(tail));
    z72_diagnostics_u32(log,"unsaved",LOAD(owed));
    z72_diagnostics_u32(log,"deleted",deleted);
    z72_diagnostics_u32(log,"kept",kept);
    z72_diagnostics_u32(log,"dropped",dropped);
    z72_diagnostics_u32(log,"auto_import",LOAD(auto_import));
    merge_import_collect(log);
}

/* At startup, and again from the GUI task while the other core is busy. The camera may go
 * straight to the menu or to playback, so this cannot wait for the first live view. */
void merge_link_start(void)
{
    if (!LOAD(ready) || z72_card_watch_install()!=Z72_INLINE_READY || started) return;
    started=1;
    if (link_start_task(link_worker)) started=2; /* Without it the big files just stay. */
}

static const struct z72_delete_observer link_observer={link_before,link_after};
static const struct z72_diagnostics_source link_diagnostics={"merge_link",merge_link_collect};
__attribute__((visibility("hidden"))) const struct z72_feature z72_merge_link={
    .load_settings=load_index,.install_hooks=merge_link_start,.update_live=merge_link_start,.deletes=&link_observer,
    .observe_shutter=merge_import_touch,.diagnostics=&link_diagnostics
};
