/* SPDX-License-Identifier: MIT */
#include "screenshots.h"
#include "extension_settings.h"
#include "card_read.h"
#include "diagnostics.h"

typedef z72_u32 u32;
enum { FILE_MISSING=0x043a0084u, PATH_BYTES=sizeof("B:\\EXTENSIONS\\SHOTS\\Z72S0000.BMP") };
static u32 next_number=1;
enum { SAVE_NONE, SAVE_GUARD, SAVE_ROOT, SAVE_FOLDER, SAVE_LOOKUP, SAVE_FULL,
       SAVE_OPEN, SAVE_WRITE, SAVE_SHORT_WRITE, SAVE_CLOSE, SAVE_DESTINATION, SAVE_RENAME, SAVE_DONE };
static u32 save_stage,save_status;

static int save_result(u32 stage,u32 status)
{
    __atomic_store_n(&save_status,status,__ATOMIC_RELAXED);
    __atomic_store_n(&save_stage,stage,__ATOMIC_RELAXED);
    return stage==SAVE_DONE;
}

static void put32(unsigned char *p,u32 value)
{
    for (u32 i=0;i<4;++i) p[i]=(unsigned char)(value>>(8*i));
}

static void bitmap_header(unsigned char *p,u32 width,u32 height)
{
    for (u32 i=0;i<SHOT_HEADER;++i) p[i]=0;
    u32 bytes=width*height*4;
    p[0]='B';p[1]='M';put32(p+2,SHOT_HEADER+bytes);put32(p+10,SHOT_HEADER);
    put32(p+14,108);put32(p+18,width);put32(p+22,0u-height);
    p[26]=1;p[28]=32;put32(p+30,3);put32(p+34,bytes);
    put32(p+38,2835);put32(p+42,2835);
    put32(p+54,0xff);put32(p+58,0xff00);put32(p+62,0xff0000);put32(p+66,0xff000000u);
    p[70]='B';p[71]='G';p[72]='R';p[73]='s';
}

u32 screenshots_file_status(const char *path)
{
    u32 file[10]={0};
    Z72_CARD_CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 status=Z72_CARD_CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (status==FS_OK && !card_close(file)) return 0;
    return status;
}

static char *numbered_path(char path[PATH_BYTES],const char *directory,const char *name)
{
    while (*directory) *path++=*directory++;
    *path++='\\';
    char *digits=path+4;
    while ((*path++=*name++)) {}
    return digits;
}

int screenshots_save(unsigned char *data,u32 width,u32 height,int gui_only)
{
    char drive=extension_settings_module_drive();
    if (!screenshots_can_write(gui_only)) return save_result(SAVE_GUARD,0);
    if (!extension_settings_directory_ready(drive)) return save_result(SAVE_ROOT,0);
    char directory[Z72_SETTINGS_PATH_BYTES];
    char *name=extension_settings_path(directory,"SHOTS","TMP");
    name[5]=0;
    u32 (*exists)(const char *)=Z72_CARD_CALL(0x104d3ef1u,u32,const char *);
    if (!exists(directory)) {
        u32 status=Z72_CARD_CALL(0x104d3ea5u,u32,const char *,u32)(directory,0x10u);
        if (status!=FS_OK && !exists(directory)) return save_result(SAVE_FOLDER,status);
    }
    char bmp[PATH_BYTES],temp[PATH_BYTES];
    char *digits=numbered_path(bmp,directory,"Z72S0000.BMP");
    char *temp_digits=numbered_path(temp,directory,"Z72S0000.TMP");
    u32 n=next_number;
    for (;n<=9999;++n) {
        if (!screenshots_can_write(gui_only)) return save_result(SAVE_GUARD,0);
        u32 value=n;
        for (int i=3;i>=0;--i) {
            digits[i]=temp_digits[i]=(char)('0'+value%10);
            value/=10;
        }
        u32 status=screenshots_file_status(bmp);
        if (status==FS_OK) continue;
        if (status!=FILE_MISSING) return save_result(SAVE_LOOKUP,status);
        status=screenshots_file_status(temp);
        if (status==FILE_MISSING) break;
        if (status!=FS_OK) return save_result(SAVE_LOOKUP,status);
    }
    if (n>9999) return save_result(SAVE_FULL,0);
    if (!screenshots_can_write(gui_only)) return save_result(SAVE_GUARD,0);
    int handle=Z72_CARD_CALL(0x105beb2bu,int,const char *,u32)(temp,0);
    if (handle<0) return save_result(SAVE_OPEN,(u32)handle);
    bitmap_header(data,width,height);
    u32 bytes=SHOT_HEADER+width*height*4,offset=0;
    u32 stage=SAVE_NONE,status=0;
    while (offset<bytes && screenshots_can_write(gui_only)) {
        u32 count=bytes-offset,actual=0;
        if (count>SHOT_WRITE_BYTES) count=SHOT_WRITE_BYTES;
        struct { u32 kind; const void *data; u32 capacity; } request={1,screenshots_stage(data+offset,count),count};
        status=Z72_CARD_CALL(0x105bea79u,u32,int,void *,u32,u32 *)(handle,&request,count,&actual);
        if (status || actual!=count) {
            stage=status ? SAVE_WRITE : SAVE_SHORT_WRITE;
            if (!status) status=actual;
            break;
        }
        offset+=count;
    }
    u32 closed=Z72_CARD_CALL(0x105be9ddu,u32,int)(handle);
    if (!stage) {
        if (closed) { stage=SAVE_CLOSE;status=closed; }
        else if (offset!=bytes || !screenshots_can_write(gui_only)) stage=SAVE_GUARD;
        else if ((status=screenshots_file_status(bmp))!=FILE_MISSING) stage=SAVE_DESTINATION;
        else {
            status=Z72_CARD_CALL(0x105beb5bu,u32,const char *,const char *)(temp,bmp);
            stage=status ? SAVE_RENAME : SAVE_DONE;
        }
    }
    if (stage==SAVE_DONE) {
        next_number=n+1;
    } else {
        Z72_CARD_CALL(0x105beb81u,u32,const char *)(temp);
    }
    return save_result(stage,status);
}

void screenshots_storage_collect(struct z72_diagnostic_log *log)
{
    static const char *const stages[]={"none","guard","settings_dir","shots_dir","lookup","full",
        "open","write","short_write","close","destination","rename","saved"};
    u32 stage=__atomic_load_n(&save_stage,__ATOMIC_RELAXED);
    z72_diagnostics_text(log,"storage",stages[stage]);
    z72_diagnostics_u32(log,"storage_status",__atomic_load_n(&save_status,__ATOMIC_RELAXED));
}
