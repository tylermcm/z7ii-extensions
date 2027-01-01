/* SPDX-License-Identifier: MIT */
/* Included by export.c. Numbered diagnostics stay on the module card. */
#include "usb_file_protocol.h"
enum { LOG_USB=0x94e6, LOG_SNAPSHOT=1, LOG_EXPORT, LOG_LIST, LOG_READ, LOG_CHUNK=16384 };
#include "usb_files.h"

/* The PTP task owns the scan until the synchronous file service returns. */
static unsigned char *listing;
static u32 list_entries(const struct settings_directory_entry *entries,u32 count)
{
    for (u32 i=0;i<count;++i) {
        const struct settings_directory_entry *e=entries+i;
        if (e->attributes&0x18u) continue;
        for (u32 kind=0;kind<3;++kind) {
            u32 n=0,j=0;
            for (;j<13;++j) {
                u32 c=e->name[0] ? e->name[j] : (unsigned char)e->alias[j];
                if (c>='a' && c<='z') c-=32;
                if (j>=5 && j<8) {
                    if (c<'0' || c>'9') break;
                    n=10*n+c-'0';
                } else if (c!=(u32)(j<5 ? names[kind][j] : ".LOG"[j-8])) break;
            }
            if (j==13) listing[n]|=1u<<kind;
        }
    }
    return 0;
}

static u32 list_logs(struct log_reply *out)
{
    char path[Z72_SETTINGS_PATH_BYTES];
    *extension_settings_path(path,names[0],"LOG")=0;
    listing=out->data;
    for (u32 i=0;i<1000;++i) listing[i]=0;
    typedef u32 (*callback)(const struct settings_directory_entry *,u32);
    u32 rc=CALL(0x104d3e93u,u32,const char *,u32,callback,u32)(path,0x27u,list_entries,0xf00u);
    listing=0;
    if (rc!=FILE_OK && rc!=FILE_MISSING) return LOG_IO;
    out->total=1000;
    return LOG_OK;
}

static u32 read_saved(struct log_reply *out)
{
    char path[Z72_SETTINGS_PATH_BYTES];
    log_path(path,out->kind,out->index,"LOG");
    u32 file[10]={0},position=0;
    CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 rc=CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (rc!=FILE_OK) return rc==FILE_MISSING ? LOG_ABSENT : LOG_IO;
    u32 offset=out->offset,total=file[6],size=total-offset;
    if (size>LOG_CHUNK) size=LOG_CHUNK;
    int read=!file[7] && total<=EXCEPTION_BYTES && offset<total &&
        (!offset || (CALL(0x104d3d91u,int,u32 *,u32,u32,u32 *)(file,offset,0,&position) && position==offset)) &&
        card_read(file,out->data,sizeof(out->data),size,offset+size==total);
    if (!card_close(file) || !read) return LOG_IO;
    out->total=total;
    return LOG_OK;
}

static u32 log_request(struct log_reply *out,char drive)
{
    if (out->action==LOG_LIST) return list_logs(out);
    if (out->action==LOG_READ) return read_saved(out);
    struct export_file files[3]={0};
    if (out->kind) {
        const volatile unsigned char *data=out->kind==1 ?
            (const volatile unsigned char *)0x12960000u : slave_exception();
        int complete;
        u32 bytes=exception_length(data,&complete);
        if (!complete && bytes<=1) return LOG_ABSENT;
        files[out->kind].data=data;
        files[out->kind].size=bytes;
    } else {
        /* The log can be longer than one chunk. The first request takes it,
         * the next ones send the rest of the same log. */
        static u32 saved;
        if (!out->offset) {
            snapshot(drive,files);
            if (log.overflow) return LOG_FULL;
            saved=out->action==LOG_EXPORT ? save_log(drive,files) : 0;
        } else {
            files[0].data=(const volatile unsigned char *)log.bytes;
            files[0].size=log.size;
        }
        if (out->action==LOG_EXPORT) {
            if (!saved) return LOG_IO;
            out->index=saved-1;
        }
    }
    const struct export_file *file=files+out->kind;
    if (out->offset>=file->size) return LOG_IO;
    out->total=file->size;
    u32 bytes=file->size-out->offset;
    if (bytes>LOG_CHUNK) bytes=LOG_CHUNK;
    for (u32 i=0;i<bytes;++i) out->data[i]=file->data[out->offset+i];
    return LOG_OK;
}

static void log_response(const u32 *packet,u32 code,u32 phase)
{
    CALL(0x1063c4fdu,void,const u32 *,u32,u32,const void *,u32)(packet,code,0,0,phase);
}

static int log_prepare(u32 context,const u32 *packet)
{
    (void)context;
    if (packet[0]==32 && packet[3]==PATH_PART && packet[4]<=sizeof(remote_path)-12) return 1;
    if (packet[0]==28 && packet[3]==FILE_RANGE && packet[6]<=FILE_CHUNK) return 1;
    if (packet[0]==28 && packet[3]==DIRECTORY && !packet[5] && !packet[6]) return 1;
    if (packet[0]==28 && packet[3]>=LOG_SNAPSHOT && packet[3]<=LOG_READ &&
        packet[4]<1000 && packet[5]<3 && packet[6]<EXCEPTION_BYTES && !(packet[6]%LOG_CHUNK) &&
        (packet[3]==LOG_READ || (!packet[4] && (packet[6]<LOG_BYTES || packet[5]) &&
         (packet[3]==LOG_SNAPSHOT || !packet[5])))) return 1;
    log_response(packet,0x201d,2);
    return 0;
}

/* The card manager owns DEVMODE. Fail closed on a missing or invalid primary
 * record, including during an OFF transition, without restoring a backup. */
static int enabled(void)
{
    char path[Z72_SETTINGS_PATH_BYTES];
    extension_settings_path(path,"DEVMODE","CFG");
    u32 file[10];
    _Alignas(64) u32 data[16];
    if (!card_open(file,path)) return 0;
    int ok=!file[7] && file[6]==12 && card_read(file,data,sizeof(data),12,1);
    return card_close(file) && ok && data[0]==0x4d443237u && data[1]==1 && data[2]==~1u;
}

static int log_execute(u32 context,const u32 *packet)
{
    (void)context;
    char drive=extension_settings_module_drive();
    if ((drive!='A' && drive!='B') || z72_photo_powering_off() || !enabled()) {
        clear_path();
        log_response(packet,0x2005,2);
        return 1;
    }
    struct z72_buffer buffer={0};
    if (!z72_buffer_acquire_local(&buffer,sizeof(struct log_reply),64,0)) {
        log_response(packet,0x2019,2);
        return 1;
    }
    struct log_reply *out=(void *)buffer.data;
    for (u32 i=0;i<64;++i) buffer.data[i]=0;
    out->magic=0x4c44375au;
    out->version=1;
    out->action=packet[3];
    out->index=packet[4];
    out->kind=packet[5];
    out->offset=packet[6];
    if (out->action>=PATH_PART) out->status=file_request(packet,out);
    else if (__atomic_exchange_n(&collecting,1,__ATOMIC_ACQUIRE)) out->status=LOG_BUSY;
    else {
        out->status=log_request(out,drive);
        __atomic_store_n(&collecting,0,__ATOMIC_RELEASE);
    }
    u32 bytes=0;
    if (!out->status) {
        if (out->action>=PATH_PART) bytes=out->count;
        else {
            bytes=out->total-out->offset;
            if (bytes>LOG_CHUNK) bytes=LOG_CHUNK;
        }
    }
    publish(out,64+bytes);
    struct { u32 size; const void *data; } part={64+bytes,out};
    int sent=CALL(0x1063c5fdu,int,const u32 *,const void *,u32,u32)(packet,&part,1,2000);
    log_response(packet,sent ? 0x2001 : 0x2007,sent ? 0 : 1);
    z72_buffer_release(&buffer);
    return 1;
}

static const struct z72_ptp_operation log_operation={
    .opcode=LOG_USB,.phase=1,.prepare=log_prepare,.execute=log_execute,.disconnect=clear_path
};
static void install_usb_log(void)
{
    z72_ptp_register(Z72_PTP_LOG,&log_operation);
}
