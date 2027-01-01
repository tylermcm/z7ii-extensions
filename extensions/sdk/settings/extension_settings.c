/* SPDX-License-Identifier: MIT */
#include "extension_settings_internal.h"
#include "card_read.h"
#include "host_version.h"

/* Fixed at module entry, before any feature can open a settings file. */
static char directory[sizeof("?:\\EXTENSIONS")];
static int startup_settings;
static z72_u32 startup_cfg_ms;
static extension_settings_save_route save_route;

/* Startup is serial. The card manager only reads DEVMODE, so defer the scan
 * until a second lookup in the same directory. */
enum index_state { UNUSED, SEEN, SCANNING, INDEXED, FALLBACK };
struct startup_index {
    enum index_state state;
    z72_u32 bits[64];
};
static struct startup_index indexes[Z72_SETTINGS_USER_SLOTS+1];
static struct startup_index *scanning;

static void extension_settings_use_drive(char drive,int startup)
{
    startup_settings=startup;
    for (z72_u32 i=0;i<=Z72_SETTINGS_USER_SLOTS;++i) indexes[i].state=UNUSED;
    directory[0]=0;
    if (drive!='A' && drive!='B') return;

    /* SD can be mounted on the other E6. Ask the file service that owns
     * the drive. C 1.70 rejects a long component before directory lookup,
     * so an empty exFAT card reports missing, not an invalid name. */
    enum { INVALID_NAME=0x80001001u };
    char path[]="?:\\EXTENSIONS";
    path[0]=drive;
    z72_u32 status=Z72_CARD_CALL(0x105bedc5u,z72_u32,const char *)(path);
    const char *tail=status==INVALID_NAME ? ":\\Z72EXT" : path+1;
    char *p=directory+1;
    while ((*p++=*tail++)) {}
    directory[0]=drive;
}

void extension_settings_init(void)
{
    int slot=z72_host_load_slot();
    extension_settings_use_drive(slot==Z72_LOAD_SLOT_CFB ? 'A' : slot==Z72_LOAD_SLOT_SD ? 'B' : 0,1);
}

void extension_settings_finish_startup(void)
{
    startup_settings=0;
}

z72_u32 extension_settings_startup_ms(void)
{
    return startup_cfg_ms;
}

char extension_settings_module_drive(void)
{
    return directory[0];
}

enum { SLOT_DIRECTORY_BYTES=sizeof(directory)+3u, SLOT_PATH_BYTES=Z72_SETTINGS_PATH_BYTES+3u };

static char *slot_directory(char *path,z72_u32 slot)
{
    char *p=path;
    for (const char *d=directory;*d;++d) *p++=*d;
    if (slot) {
        *p++='\\';
        *p++='U';
        *p++=(char)('0'+slot);
    }
    *p=0;
    return p;
}

static char *settings_path(char *path,const char *name,const char suffix[3],z72_u32 slot)
{
    char *p=slot_directory(path,slot);
    *p++='\\';
    char *filename=p;
    while (p-filename<8 && *name && *name!='.') *p++=*name++;
    *p++='.';
    for (int i=0;i<3;++i) *p++=suffix[i];
    *p=0;
    return filename;
}

char *extension_settings_path(char path[Z72_SETTINGS_PATH_BYTES],const char *name,const char suffix[3])
{
    return settings_path(path,name,suffix,0);
}

int extension_settings_record_valid(const struct extension_settings_file *settings,
                                    const z72_u32 *words,z72_u32 count,extension_record_valid valid)
{
    return valid ? valid(words,count) : count==1 && settings->valid && settings->valid(words[0]);
}

enum { SCAN_BATCH=16, CFG_NAME_BYTES=sizeof("12345678.CFG"), FILE_MISSING=0x043a0084u };
typedef z72_u32 (*directory_callback)(const struct settings_directory_entry *,z72_u32);

/* A collision only causes an extra open. The file service and read_record
 * still check the actual name, magic, length, complements and validator. */
static z72_u32 filename_hash(const char *alias,const unsigned short *wide)
{
    z72_u32 hash=2166136261u;
    for (z72_u32 i=0;i<CFG_NAME_BYTES;++i) {
        z72_u32 c=wide ? wide[i] : (unsigned char)alias[i];
        if (!c) return hash;
        if (c>='a' && c<='z') c-=32;
        hash=(hash^c)*16777619u;
    }
    return 0;
}

static z72_u32 index_files(const struct settings_directory_entry *entries,z72_u32 count)
{
    for (z72_u32 i=0;i<count;++i) {
        const struct settings_directory_entry *entry=&entries[i];
        if (entry->attributes&0x18u) continue;
        z72_u32 h=filename_hash(entry->alias,0);
        scanning->bits[(h>>5)&63u]|=1u<<(h&31u);
        if (entry->name[0]) {
            h=filename_hash(0,entry->name);
            scanning->bits[(h>>5)&63u]|=1u<<(h&31u);
        }
        scanning->state=INDEXED;
    }
    return 0;
}

static int may_exist(z72_u32 slot,const char *name)
{
    struct startup_index *index=&indexes[slot];
    if (index->state==UNUSED) {
        index->state=SEEN;
        return 1;
    }
    if (index->state==SEEN) {
        char path[SLOT_DIRECTORY_BYTES+1];
        char *end=slot_directory(path,slot);
        *end++='\\';
        *end=0;
        for (z72_u32 i=0;i<64;++i) index->bits[i]=0;
        scanning=index;
        index->state=SCANNING;
        z72_u32 status=Z72_CARD_CALL(0x104d3e93u,z72_u32,const char *,z72_u32,directory_callback,z72_u32)(
            path,0x27u,index_files,0xf00u);
        scanning=0;
        /* The native scanner can signal EOF as FILE_MISSING after callbacks. */
        if (index->state!=INDEXED || (status!=FS_OK && status!=FILE_MISSING)) index->state=FALLBACK;
    }
    z72_u32 h=filename_hash(name,0);
    return index->state!=INDEXED || (index->bits[(h>>5)&63u] & (1u<<(h&31u)));
}

/* Magic, both copies of each word, and an EOF byte, rounded to cache lines. */
enum { RECORD_BUFFER_WORDS=(2u+2u*Z72_SETTINGS_RECORD_WORDS+15u)&~15u };

static z72_u32 read_record(const struct extension_settings_file *settings,const char *path,
                           z72_u32 capacity,extension_record_valid valid,z72_u32 *data)
{
    z72_u32 file[10];
    if (!card_open(file,path)) return 0;
    z72_u32 bytes=file[6], count=bytes/8;
    int read=!file[7] && count && count<=capacity && count<=Z72_SETTINGS_RECORD_WORDS &&
        bytes==4+8*count && card_read(file,data,RECORD_BUFFER_WORDS*sizeof(*data),bytes,1);
    if (!card_close(file) || !read || data[0]!=settings->magic) return 0;
    for (z72_u32 i=0;i<count;++i) {
        if (data[2+i*2]!=~data[1+i*2]) return 0;
        data[i]=data[1+i*2];
    }
    return extension_settings_record_valid(settings,data,count,valid) ? count : 0;
}

z72_u32 extension_settings_read_slot(struct extension_settings_file *settings,z72_u32 *words,
                                     z72_u32 capacity,extension_record_valid valid,z72_u32 slot)
{
    if (slot>Z72_SETTINGS_USER_SLOTS) return 0;
    settings->drive=directory[0];
    if (!settings->drive) return 0;
    const int startup=startup_settings;
    z72_u32 start=startup ? Z72_CARD_CALL(0x1062e59du,z72_u32,void)() : 0;
    _Alignas(64) z72_u32 data[RECORD_BUFFER_WORDS];
    char path[SLOT_PATH_BYTES];
    char *name=settings_path(path,settings->stem,"CFG",slot);
    z72_u32 count=0;
    if (!startup || may_exist(slot,name)) count=read_record(settings,path,capacity,valid,data);
    if (!count) {
        settings_path(path,settings->stem,"BAK",slot);
        if (!startup || may_exist(slot,name)) count=read_record(settings,path,capacity,valid,data);
    }
    for (z72_u32 i=0;i<count;++i) words[i]=data[i];
    if (startup) startup_cfg_ms+=Z72_CARD_CALL(0x1062e59du,z72_u32,void)()-start;
    return count;
}

z72_u32 extension_settings_load_record(struct extension_settings_file *settings,z72_u32 *words,
                                       z72_u32 capacity,extension_record_valid valid)
{
    return extension_settings_read_slot(settings,words,capacity,valid,0);
}

int extension_settings_select(struct extension_settings_file *settings)
{
    z72_u32 word;
    return extension_settings_load_record(settings,&word,1,0) ? (int)word : -1;
}

static int directory_exists(const char *path)
{
    return Z72_CARD_CALL(0x104d3ef1u,z72_u32,const char *)(path)!=0;
}

static int ensure_directory(const char *path)
{
    return directory_exists(path) ||
           Z72_CARD_CALL(0x104d3ea5u,z72_u32,const char *,z72_u32)(path,0x10u)==FS_OK ||
           directory_exists(path);
}

int extension_settings_directory_ready(char drive)
{
    return drive && drive==directory[0] && ensure_directory(directory);
}

int extension_settings_slot_exists(z72_u32 slot)
{
    if (!directory[0] || slot>Z72_SETTINGS_USER_SLOTS) return 0;
    char path[SLOT_DIRECTORY_BYTES];
    slot_directory(path,slot);
    return directory_exists(path);
}

/* The file service runs the callback while scanning. Delete only after it returns. */
static struct {
    char names[SCAN_BATCH][CFG_NAME_BYTES];
    z72_u32 count;
    int primary;
} reset_scan;

static z72_u32 collect_settings_files(const struct settings_directory_entry *entries,z72_u32 count)
{
    for (z72_u32 i=0;i<count && reset_scan.count<SCAN_BATCH;++i) {
        const struct settings_directory_entry *entry=&entries[i];
        if (entry->attributes&0x18u) continue;
        char *name=reset_scan.names[reset_scan.count];
        z72_u32 n=0;
        for (;n<CFG_NAME_BYTES;++n) {
            z72_u32 ch=entry->name[0] ? entry->name[n] : (unsigned char)entry->alias[n];
            if (ch && (ch>127 || (ch!='.' && !name_char((unsigned char)ch)))) {
                n=CFG_NAME_BYTES;
                break;
            }
            name[n]=(char)ch;
            if (!ch) break;
        }
        if (n<5 || n==CFG_NAME_BYTES || name[n-4]!='.' || !name_char((unsigned char)name[0])) continue;
        const char *suffix=&name[n-3];
        int a=suffix[0]|32,b=suffix[1]|32,c=suffix[2]|32;
        int cfg=a=='c' && b=='f' && c=='g';
        int backup=a=='b' && b=='a' && c=='k';
        int temp=a=='t' && b=='m' && c=='p';
        if (reset_scan.primary ? cfg : (backup || temp)) ++reset_scan.count;
    }
    return reset_scan.count==SCAN_BATCH;
}

static int remove_slot_files(char *path,char *filename,int primary)
{
    do {
        reset_scan.count=0;
        reset_scan.primary=primary;
        *filename=0;
        z72_u32 status=Z72_CARD_CALL(0x104d3e93u,z72_u32,const char *,z72_u32,directory_callback,z72_u32)(
            path,0x27u,collect_settings_files,0xf00u);
        if (status!=FS_OK && status!=FILE_MISSING) return 0;
        int ok=1;
        for (z72_u32 i=0;i<reset_scan.count;++i) {
            const char *name=reset_scan.names[i];
            for (char *p=filename;(*p=*name);++p,++name) {}
            if (Z72_CARD_CALL(0x105beb81u,z72_u32,const char *)(path)) ok=0;
        }
        if (!ok) return 0;
    } while (reset_scan.count==SCAN_BATCH);
    return 1;
}

int extension_settings_clear_slot(z72_u32 slot)
{
    if (!directory[0] || !slot || slot>Z72_SETTINGS_USER_SLOTS) return 0;
    char path[SLOT_PATH_BYTES];
    char *end=slot_directory(path,slot);
    if (!directory_exists(path)) return 1;
    *end++='\\';
    /* Remove backups first so a deleted CFG cannot come back through recovery. */
    return remove_slot_files(path,end,0) && remove_slot_files(path,end,1);
}

int extension_settings_write_slot(const struct extension_settings_file *settings,const z72_u32 *words,
                                  z72_u32 count,extension_record_valid valid,z72_u32 slot)
{
    if (slot>Z72_SETTINGS_USER_SLOTS || !count || count>Z72_SETTINGS_RECORD_WORDS ||
        !extension_settings_record_valid(settings,words,count,valid) ||
        !extension_settings_directory_ready(settings->drive)) return 0;
    if (startup_settings) indexes[slot].state=FALLBACK;
    if (slot) {
        char dir[SLOT_DIRECTORY_BYTES];
        slot_directory(dir,slot);
        if (!ensure_directory(dir)) return 0;
    }
    char path[SLOT_PATH_BYTES],temp[SLOT_PATH_BYTES],backup[SLOT_PATH_BYTES];
    settings_path(path,settings->stem,"CFG",slot);
    settings_path(temp,settings->stem,"TMP",slot);
    settings_path(backup,settings->stem,"BAK",slot);
    _Alignas(64) z72_u32 data[RECORD_BUFFER_WORDS];
    data[0]=settings->magic;
    for (z72_u32 i=0;i<count;++i) {
        data[1+2*i]=words[i];
        data[2+2*i]=~words[i];
    }
    const z72_u32 bytes=4+8*count;
    int handle=Z72_CARD_CALL(0x105beb2bu,int,const char *,z72_u32)(temp,0);
    if (handle<0) return 0;
    z72_u32 actual=0;
    struct { z72_u32 kind; void *buffer; z72_u32 capacity; } request={1,data,bytes};
    publish(data,sizeof(data));
    z72_u32 wrote=Z72_CARD_CALL(0x105bea79u,z72_u32,int,void *,z72_u32,z72_u32 *)(handle,&request,bytes,&actual);
    z72_u32 closed=Z72_CARD_CALL(0x105be9ddu,z72_u32,int)(handle);
    z72_u32 (*remove_file)(const char *)=Z72_CARD_CALL(0x105beb81u,z72_u32,const char *);
    z72_u32 (*rename_file)(const char *,const char *)=Z72_CARD_CALL(0x105beb5bu,z72_u32,const char *,const char *);
    if (wrote || closed || actual!=bytes || read_record(settings,temp,count,valid,data)!=count) goto failed;

    for (z72_u32 i=0;i<count;++i) if (data[i]!=words[i]) goto failed;

    z72_u32 file[10];
    int backed_up=0;
    if (card_open(file,path)) {
        if (!card_close(file)) goto failed;
        if (card_open(file,backup)) {
            if (!card_close(file)) goto failed;
            /* Retain a valid backup when the previous primary was damaged. */
            if (!read_record(settings,path,Z72_SETTINGS_RECORD_WORDS,valid,data) &&
                 read_record(settings,backup,Z72_SETTINGS_RECORD_WORDS,valid,data)) {
                if (remove_file(path)) goto failed;
            } else {
                if (remove_file(backup) || rename_file(path,backup)) goto failed;
                backed_up=1;
            }
        } else {
            if (rename_file(path,backup)) goto failed;
            backed_up=1;
        }
    }
    if (!rename_file(temp,path)) {
        remove_file(backup);
        return 1;
    }
    if (backed_up) rename_file(backup,path);
failed:
    remove_file(temp);
    return 0;
}

void extension_settings_route_saves(extension_settings_save_route route) { save_route=route; }

int extension_settings_save_record(const struct extension_settings_file *settings,const z72_u32 *words,
                                   z72_u32 count,extension_record_valid valid)
{
    int result=save_route ? save_route(settings,words,count,valid) : -1;
    return result>=0 ? result : extension_settings_write_slot(settings,words,count,valid,0);
}

int extension_settings_save(const struct extension_settings_file *settings,z72_u32 value)
{
    return extension_settings_save_record(settings,&value,1,0);
}
