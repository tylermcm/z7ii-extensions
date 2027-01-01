/* SPDX-License-Identifier: MIT */
/* Included by stage.c. The PTP task owns the file handle and its staging buffer. */
#include "photo_capture_state.h"

enum { FILE_MKDIR=9, FILE_DELETE, FILE_RENAME_FROM, FILE_RENAME_TO,
       FILE_BEGIN, FILE_VERIFY, FILE_COMMIT, FILE_CANCEL };
enum { FILE_EXISTS=5, FILE_PROTECTED, FILE_CHANGED, FILE_BACKUP };
enum { FILE_CLOSED, FILE_WRITING, FILE_VERIFYING, FILE_VERIFIED };
enum { PATH_LIMIT=256, SIBLING_BYTES=13 };

static struct {
    char path[PATH_LIMIT], temporary[PATH_LIMIT], backup[PATH_LIMIT];
    u64 size, offset, previous_size;
    u32 phase, crc, replace;
    int writer;
    u32 reader[10];
} file_write;
static char rename_from[PATH_LIMIT];
static u64 rename_size;

static void copy_path(char *out,const char *in)
{
    while ((*out++=*in++)) {}
}

static void cancel_file_write(void)
{
    if (file_write.phase==FILE_WRITING) NATIVE(0x105be9ddu,u32,int)(file_write.writer);
    if (file_write.phase==FILE_VERIFYING) card_close(file_write.reader);
    if (file_write.temporary[0]) NATIVE(0x105beb81u,u32,const char *)(file_write.temporary);
    file_write.phase=FILE_CLOSED;
    file_write.temporary[0]=0;
    rename_from[0]=0;
}

static int same_component(const char *a,const char *b)
{
    while (*b) {
        unsigned char c=(unsigned char)*a++;
        if (c>='a' && c<='z') c-=32;
        if (c!=(unsigned char)*b++) return 0;
    }
    return !*a || *a=='\\';
}

static int allowed_path(const char *path)
{
    const char *first=path+3;
    if (!*first || same_component(first,"Z72DEV")) return 0;
    const char *part=first;
    for (;;) {
        const char *end=part;
        for (;*end && *end!='\\';++end) {
            if (*end=='"' || *end=='<' || *end=='>' || *end=='|') return 0;
        }
        if (end==part || end[-1]=='.' || end[-1]==' ') return 0;
        if (!*end) break;
        part=end+1;
    }
    if (part==first && (same_component(first,"Z72APP.BIN") || same_component(first,"Z72MAIN.BIN") ||
        same_component(first,"Z72SLV.BIN") || same_component(first,"Z72SMAIN.BIN"))) return 0;
    if (same_component(first,"ASPEC") && (same_component(part,"COREM.APM") ||
        same_component(part,"CORES.APM"))) return 0;
    if (same_component(first,"EXTENSIONS") || same_component(first,"Z72EXT")) {
        if (same_component(part,"DEVMODE.CFG") || same_component(part,"DEVMODE.BAK") ||
            same_component(part,"DEVMODE.TMP") || same_component(part,"USBREL.CFG") ||
            same_component(part,"USBREL.BAK") || same_component(part,"USBREL.TMP")) return 0;
    }
    return 1;
}

static u32 parent_length(const char *path)
{
    u32 parent=0;
    for (u32 i=0;path[i];++i) if (path[i]=='\\') parent=i+1;
    return parent;
}

static void sibling_path(char *out,const char *path,u32 parent,u32 id,const char *suffix)
{
    static const char hex[]="0123456789ABCDEF";
    for (u32 i=0;i<parent;++i) *out++=path[i];
    *out++='Z';
    *out++='T';
    for (int shift=20;shift>=0;shift-=4) *out++=hex[(id>>shift)&15u];
    copy_path(out,suffix);
}

static u32 file_info(const char *path,u64 *size)
{
    if (NATIVE(0x104d3ef1u,u32,const char *)(path)) return FILE_PROTECTED;
    u32 file[10]={0};
    NATIVE(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 rc=NATIVE(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (rc!=FS_OK) return rc==FILE_MISSING ? LOG_ABSENT : LOG_IO;
    *size=((u64)file[7]<<32)|file[6];
    return card_close(file) ? LOG_OK : LOG_IO;
}

static int file_target_ready(const char *path)
{
    return !z72_photo_powering_off() && z72_ready_drive(path[0]=='B' ? Z72_CARD_SD : Z72_CARD_CFB);
}

static u32 begin_file_write(const u32 *packet)
{
    const u64 size=((u64)packet[5]<<32)|packet[4];
    const u32 id=packet[6],replace=packet[7],parent=parent_length(remote_path);
    if (!id || id>0xffffffu || replace>1 || packet[5]>0x7fffffffu || parent+SIBLING_BYTES>PATH_LIMIT)
        return LOG_IO;
    u64 existing=0;
    u32 rc=file_info(remote_path,&existing);
    if (rc==LOG_OK && !replace) return FILE_EXISTS;
    if (rc==LOG_ABSENT && replace) return FILE_CHANGED;
    if (rc!=LOG_OK && rc!=LOG_ABSENT) return rc;
    char temporary[PATH_LIMIT],backup[PATH_LIMIT];
    sibling_path(temporary,remote_path,parent,id,".TMP");
    sibling_path(backup,remote_path,parent,id,".BAK");
    if (same_component(remote_path+parent,temporary+parent) ||
        same_component(remote_path+parent,backup+parent)) return FILE_EXISTS;
    if (file_info(temporary,&file_write.previous_size)!=LOG_ABSENT ||
        file_info(backup,&file_write.previous_size)!=LOG_ABSENT) return FILE_EXISTS;
    int handle=NATIVE(0x105beb2bu,int,const char *,u32)(temporary,0);
    if (handle<0) return LOG_IO;
    copy_path(file_write.path,remote_path);
    copy_path(file_write.temporary,temporary);
    copy_path(file_write.backup,backup);
    file_write.previous_size=existing;
    file_write.writer=handle;
    file_write.offset=file_write.crc=0;
    file_write.size=size;
    file_write.replace=replace;
    file_write.phase=FILE_WRITING;
    return LOG_OK;
}

static u32 verify_file_write(struct log_reply *out)
{
    if (file_write.phase==FILE_WRITING) {
        if (file_write.offset!=file_write.size) return FILE_CHANGED;
        file_write.phase=FILE_CLOSED;
        if (NATIVE(0x105be9ddu,u32,int)(file_write.writer) ||
            !card_open(file_write.reader,file_write.temporary)) return LOG_IO;
        file_write.phase=FILE_VERIFYING;
        file_write.offset=0;
        if ((((u64)file_write.reader[7]<<32)|file_write.reader[6])!=file_write.size) return FILE_CHANGED;
    }
    if (file_write.phase!=FILE_VERIFYING) return LOG_IO;
    u64 remaining=file_write.size-file_write.offset;
    u32 bytes=remaining>CHUNK ? CHUNK : (u32)remaining;
    if (bytes && !card_read(file_write.reader,out->data,sizeof(out->data),bytes,bytes==remaining))
        return LOG_IO;
    if (bytes) file_write.crc=NATIVE(0x105ad2d3u,u32,u32,const void *,u32)(file_write.crc,out->data,bytes);
    file_write.offset+=bytes;
    if (bytes==remaining) {
        file_write.phase=FILE_CLOSED;
        if (!card_close(file_write.reader)) return LOG_IO;
        file_write.phase=FILE_VERIFIED;
    }
    out->total=(u32)file_write.offset;
    out->total_high=(u32)(file_write.offset>>32);
    out->offset=file_write.crc;
    out->more=file_write.phase==FILE_VERIFYING;
    return LOG_OK;
}

static u32 commit_file_write(u32 crc,struct log_reply *out)
{
    if (file_write.phase!=FILE_VERIFIED || crc!=file_write.crc) return FILE_CHANGED;
    u64 current=0;
    const u32 rc=file_info(file_write.path,&current);
    if (file_write.replace ? (rc!=LOG_OK || current!=file_write.previous_size) : rc!=LOG_ABSENT)
        return FILE_CHANGED;
    u32 (*move)(const char *,const char *)=NATIVE(0x105beb5bu,u32,const char *,const char *);
    if (file_write.replace && (file_info(file_write.backup,&current)!=LOG_ABSENT ||
        move(file_write.path,file_write.backup))) return LOG_IO;
    if (move(file_write.temporary,file_write.path)) {
        if (file_write.replace && move(file_write.backup,file_write.path)) return FILE_BACKUP;
        return LOG_IO;
    }
    file_write.phase=FILE_CLOSED;
    file_write.temporary[0]=0;
    if (file_write.replace && NATIVE(0x105beb81u,u32,const char *)(file_write.backup)) out->more=1;
    return LOG_OK;
}

static u32 modify_file(const u32 *packet,struct log_reply *out)
{
    const u32 action=packet[3];
    if (action==FILE_CANCEL) {
        cancel_file_write();
        return LOG_OK;
    }
    if (action==FILE_VERIFY || action==FILE_COMMIT) {
        if (!file_write.phase || !file_target_ready(file_write.path)) return LOG_BUSY;
        u32 rc=action==FILE_VERIFY ? verify_file_write(out) : commit_file_write(packet[4],out);
        if (rc) cancel_file_write();
        return rc;
    }
    if (file_write.phase) return LOG_BUSY;
    if (!card_path() || !allowed_path(remote_path)) return FILE_PROTECTED;
    if (!file_target_ready(remote_path)) return LOG_BUSY;
    if (action==FILE_BEGIN) return begin_file_write(packet);
    u64 size=0;
    u32 rc=file_info(remote_path,&size);
    if (action==FILE_MKDIR) {
        if (rc!=LOG_ABSENT) return rc==LOG_OK || rc==FILE_PROTECTED ? FILE_EXISTS : rc;
        return NATIVE(0x104d3ea5u,u32,const char *,u32)(remote_path,0x10u)==FS_OK ? LOG_OK : LOG_IO;
    }
    if (action==FILE_RENAME_TO) {
        u32 parent=parent_length(remote_path);
        if (!rename_from[0] || parent!=parent_length(rename_from)) return FILE_PROTECTED;
        for (u32 i=0;i<parent;++i) if (rename_from[i]!=remote_path[i]) return FILE_PROTECTED;
        if (rc!=LOG_ABSENT) return rc==LOG_OK || rc==FILE_PROTECTED ? FILE_EXISTS : rc;
        if (file_info(rename_from,&size)!=LOG_OK || size!=rename_size) return FILE_CHANGED;
        rc=NATIVE(0x105beb5bu,u32,const char *,const char *)(rename_from,remote_path) ? LOG_IO : LOG_OK;
        rename_from[0]=0;
        return rc;
    }
    if (rc!=LOG_OK) return rc;
    if (size!=(((u64)packet[5]<<32)|packet[4])) return FILE_CHANGED;
    if (action==FILE_DELETE)
        return NATIVE(0x105beb81u,u32,const char *)(remote_path) ? LOG_IO : LOG_OK;
    copy_path(rename_from,remote_path);
    rename_size=size;
    return LOG_OK;
}
