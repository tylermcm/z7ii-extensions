/* SPDX-License-Identifier: MIT */
#include "extension_settings.h"
#include "card_read.h"
#include "host_version.h"

/* Fixed at module entry, before any feature can open a settings file. */
static char directory[sizeof("?:\\EXTENSIONS")];
static int startup_settings;
static z72_u32 startup_cfg_ms;

static void extension_settings_use_drive(char drive,int startup)
{
    startup_settings=startup;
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

char *extension_settings_path(char path[Z72_SETTINGS_PATH_BYTES],const char *name,const char suffix[3])
{
    char *p=path;
    for (const char *d=directory;*d;++d) *p++=*d;
    *p++='\\';
    char *filename=p;
    while (p-filename<8 && *name && *name!='.') *p++=*name++;
    *p++='.';
    for (int i=0;i<3;++i) *p++=suffix[i];
    *p=0;
    return filename;
}

/* Include the magic and both copies of each word, rounded to cache lines. */
enum { RECORD_WORDS=32, RECORD_BUFFER_WORDS=(1+2*RECORD_WORDS+15)&~15u };

static z72_u32 read_record(const struct extension_settings_file *settings,const char *path,
                           z72_u32 *words,z72_u32 capacity,extension_record_valid valid)
{
    z72_u32 file[10];
    _Alignas(64) z72_u32 data[RECORD_BUFFER_WORDS];
    if (!card_open(file,path)) return 0;
    z72_u32 bytes=file[6], count=bytes/8;
    int read=!file[7] && count && count<=capacity && count<=RECORD_WORDS &&
        bytes==4+8*count && card_read(file,data,sizeof(data),bytes,1);
    if (!card_close(file) || !read || data[0]!=settings->magic) return 0;
    for (z72_u32 i=0;i<count;++i) {
        if (data[2+i*2]!=~data[1+i*2]) return 0;
        data[i]=data[1+i*2];
    }
    if (!(valid ? valid(data,count) : count==1 && settings->valid(data[0]))) return 0;
    for (z72_u32 i=0;i<count;++i) words[i]=data[i];
    return count;
}

z72_u32 extension_settings_load_record(struct extension_settings_file *settings,z72_u32 *words,
                                       z72_u32 capacity,extension_record_valid valid)
{
    settings->drive=directory[0];
    if (!settings->drive) return 0;
    const int startup=startup_settings;
    z72_u32 start=startup ? Z72_CARD_CALL(0x1062e59du,z72_u32,void)() : 0;
    char path[Z72_SETTINGS_PATH_BYTES];
    extension_settings_path(path,settings->stem,"CFG");
    z72_u32 count=read_record(settings,path,words,capacity,valid);
    if (!count) {
        extension_settings_path(path,settings->stem,"BAK");
        count=read_record(settings,path,words,capacity,valid);
    }
    if (startup) startup_cfg_ms+=Z72_CARD_CALL(0x1062e59du,z72_u32,void)()-start;
    return count;
}

int extension_settings_select(struct extension_settings_file *settings)
{
    z72_u32 word;
    return extension_settings_load_record(settings,&word,1,0) ? (int)word : -1;
}

int extension_settings_directory_ready(char drive)
{
    if (!drive || drive!=directory[0]) return 0;
    z72_u32 (*exists)(const char *)=Z72_CARD_CALL(0x104d3ef1u,z72_u32,const char *);
    return exists(directory) || Z72_CARD_CALL(0x104d3ea5u,z72_u32,const char *,z72_u32)(directory,0x10u)==FS_OK ||
           exists(directory);
}

int extension_settings_save_record(const struct extension_settings_file *settings,const z72_u32 *words,
                                   z72_u32 count,extension_record_valid valid)
{
    if (!count || count>RECORD_WORDS ||
        !(valid ? valid(words,count) : count==1 && settings->valid(words[0])) ||
        !extension_settings_directory_ready(settings->drive)) return 0;
    char path[Z72_SETTINGS_PATH_BYTES],temp[Z72_SETTINGS_PATH_BYTES],backup[Z72_SETTINGS_PATH_BYTES];
    extension_settings_path(path,settings->stem,"CFG");
    extension_settings_path(temp,settings->stem,"TMP");
    extension_settings_path(backup,settings->stem,"BAK");
    _Alignas(64) z72_u32 data[RECORD_BUFFER_WORDS]={settings->magic};
    z72_u32 verify[RECORD_WORDS];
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
    if (wrote || closed || actual!=bytes || read_record(settings,temp,verify,count,valid)!=count) goto failed;

    for (z72_u32 i=0;i<count;++i) if (verify[i]!=words[i]) goto failed;

    z72_u32 file[10];
    int backed_up=0;
    if (card_open(file,path)) {
        if (!card_close(file)) goto failed;
        if (card_open(file,backup)) {
            if (!card_close(file)) goto failed;
            /* Retain a valid backup when the previous primary was damaged. */
            if (!read_record(settings,path,verify,count,valid) && read_record(settings,backup,verify,count,valid)) {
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

int extension_settings_save(const struct extension_settings_file *settings,z72_u32 value)
{
    return extension_settings_save_record(settings,&value,1,0);
}
