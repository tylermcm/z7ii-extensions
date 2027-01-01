/* SPDX-License-Identifier: MIT */
#include "stage.h"
#include "card_read.h"
#include "card_slots.h"
#ifdef Z72_CARD_DEV_PAIR
#include "dev_pair.h"
#include "dev_restart.h"
#endif

typedef z72_u32 u32;
#define NATIVE(a,result,...) ((result (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))

enum {
    CONTROL=0x94e4, PUT=0x94e5, CHUNK=65536, FILE_MAX=4u<<20,
    PAIR_MAGIC=0x5032375au, VERSION=1, HEADER_BYTES=16, MIN_IMAGE=128,
    PTP_OK=0x2001, PTP_ERROR=0x2002, PTP_INCOMPLETE=0x2007, PTP_PARAMETER=0x201d,
    FILE_MISSING=0x043a0084u, TABLE_CACHE=0xb2a4e220u, SAVED_COMMAND=0xb2a4e0bcu,
    PTP_TRANSPORT=0xb18118b4u, PTP_USB=0xb1811968u,
    RECEIVE_SLOT=0xb188b780u, RECEIVE_NATIVE=0x10463b61u
};
enum { STATUS, BEGIN, VERIFY, ABORT };
enum { IDLE, WRITING, READING, STAGED };

#ifdef Z72_CARD_DEV_PAIR
#include "../../extensions/plugins/diagnostics/usb_file_protocol.h"
enum { CARD_FILES=0x94e7, CARD_SLOTS=8, FILE_OK=FS_OK };
#define CALL NATIVE
#include "../../extensions/plugins/diagnostics/usb_files.h"
#undef CALL
#endif

static struct {
    u32 phase,id,size,offset,expected_crc,read_crc;
    int writer;
    u32 reader[10];
    char temporary[23],staged[23];
} upload;
static u32 pending;
static _Alignas(64) unsigned char read_buffer[CHUNK+128];
static _Alignas(64) u32 status[8];

#ifdef Z72_CARD_DEV_PAIR
#include "dev_file_write.h"
#endif

static void response(const u32 *packet,u32 code,u32 phase)
{
    NATIVE(0x1063c4fdu,void,const u32 *,u32,u32,const void *,u32)(packet,code,0,0,phase);
}

static int send_record(const u32 *packet)
{
    publish(status,sizeof(status));
    struct { u32 size; const void *data; } part={sizeof(status),status};
    int sent=NATIVE(0x1063c5fdu,int,const u32 *,const void *,u32,u32)(packet,&part,1,2000);
    if (!sent) z72_stage_abort();
    response(packet,sent ? PTP_OK : PTP_INCOMPLETE,sent ? 0 : 1);
    return sent;
}

static void send_status(const u32 *packet)
{
    status[0]=PAIR_MAGIC;
    status[1]=VERSION;
    status[2]=upload.phase;
    status[3]=upload.id;
    status[4]=upload.size;
    status[5]=upload.offset;
    status[6]=upload.read_crc;
    status[7]=(unsigned char)upload.staged[0];
    send_record(packet);
}

void z72_stage_abort(void)
{
#ifdef Z72_CARD_DEV_PAIR
    clear_path();
    cancel_file_write();
#endif
    pending=0;
    if (upload.phase==WRITING || upload.phase==READING) {
        if (upload.phase==WRITING) NATIVE(0x105be9ddu,u32,int)(upload.writer);
        else card_close(upload.reader);
        NATIVE(0x105beb81u,u32,const char *)(upload.temporary);
    }
    upload.phase=IDLE;
    upload.id=upload.size=upload.offset=upload.read_crc=0;
    upload.staged[0]=0;
}

static int file_missing(const char *path)
{
    u32 file[10];
    for (u32 i=0;i<10;++i) ((volatile u32 *)file)[i]=0;
    NATIVE(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 result=NATIVE(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (result==FS_OK) card_close(file);
    return result==FILE_MISSING;
}

static void make_path(char *path,char drive,u32 id,const char *suffix)
{
    static const char digits[]="0123456789ABCDEF";
    const char *directory=":\\Z72DEV\\";
    *path++=drive;
    while (*directory) *path++=*directory++;
    for (unsigned i=0;i<8;++i) {
        *path++=digits[id>>28];
        id<<=4;
    }
    while ((*path++=*suffix++)) {}
}

static int begin(const u32 *packet)
{
    if (upload.phase==WRITING || upload.phase==READING) return 0;
    u32 slot=packet[4],id=packet[5],size=packet[6];
    if (slot>Z72_CARD_SD || !id || size<HEADER_BYTES+2u*MIN_IMAGE || size>HEADER_BYTES+2u*FILE_MAX) return 0;
    char drive=z72_ready_drive(slot);
    if (!drive) return 0;
    char directory[]={drive,':','\\','Z','7','2','D','E','V',0};
    if (!NATIVE(0x104d3ef1u,u32,const char *)(directory) &&
        NATIVE(0x104d3ea5u,u32,const char *,u32)(directory,0x10u)!=FS_OK) return 0;
    char temporary[sizeof(upload.temporary)],staged[sizeof(upload.staged)];
    make_path(temporary,drive,id,".TMP");
    make_path(staged,drive,id,".PAK");
    if (!file_missing(temporary) || !file_missing(staged)) return 0;
    int handle=NATIVE(0x105beb2bu,int,const char *,u32)(temporary,0);
    if (handle<0) return 0;
    for (unsigned i=0;i<sizeof(upload.temporary);++i) {
        upload.temporary[i]=temporary[i];
        upload.staged[i]=staged[i];
    }
    upload.writer=handle;
    upload.id=id;
    upload.size=size;
    upload.expected_crc=packet[7];
    upload.offset=upload.read_crc=0;
    upload.phase=WRITING;
    return 1;
}

static int valid_header(void)
{
    const u32 *header=(const void *)read_buffer;
    return header[0]==PAIR_MAGIC && header[1]==VERSION &&
           header[2]>=MIN_IMAGE && header[2]<=FILE_MAX && header[3]>=MIN_IMAGE && header[3]<=FILE_MAX &&
           HEADER_BYTES+header[2]+header[3]==upload.size;
}

static int verify(void)
{
    if (upload.phase==WRITING && upload.offset==upload.size) {
        int closed=!NATIVE(0x105be9ddu,u32,int)(upload.writer);
        upload.phase=IDLE;
        if (!closed || !card_open(upload.reader,upload.temporary)) goto invalid;
        upload.phase=READING;
        upload.offset=0;
        if (upload.reader[6]!=upload.size || upload.reader[7]) goto invalid;
    }
    if (upload.phase!=READING) return 0;
    u32 remaining=upload.size-upload.offset;
    u32 bytes=remaining<CHUNK ? remaining : CHUNK;
    if (!card_read(upload.reader,read_buffer,sizeof(read_buffer),bytes,bytes==remaining) ||
        (!upload.offset && !valid_header())) goto invalid;
    upload.read_crc=NATIVE(0x105ad2d3u,u32,u32,const void *,u32)(upload.read_crc,read_buffer,bytes);
    upload.offset+=bytes;
    if (upload.offset==upload.size) {
        int closed=card_close(upload.reader);
        upload.phase=IDLE;
        if (!closed || upload.read_crc!=upload.expected_crc || !file_missing(upload.staged) ||
            NATIVE(0x105beb5bu,u32,const char *,const char *)(upload.temporary,upload.staged)) goto invalid;
        upload.phase=STAGED;
    }
    return 1;

invalid:
    if (upload.phase==READING) card_close(upload.reader);
    NATIVE(0x105beb81u,u32,const char *)(upload.temporary);
    upload.phase=IDLE;
    return 0;
}

static int control_prepare(u32 context,const u32 *packet)
{
    (void)context;
#ifdef Z72_CARD_DEV_PAIR
    if (packet[0]>=16 && (z72_restart_pending() || file_write.phase) && packet[3]!=STATUS &&
        packet[3]!=Z72_DEV_BOOT_STATUS && packet[3]!=Z72_DEV_RELEASE_STATUS) {
        response(packet,0x2019,2);
        return 0;
    }
    if ((packet[0]==16 && packet[3]==Z72_DEV_RESTART_CHECK) ||
        (packet[0]==20 && packet[3]==Z72_DEV_RESTART)) return 1;
#endif
    if (packet[0]>=16 && packet[3]<=ABORT && packet[0]==(packet[3]==BEGIN ? 32u : 16u)) return 1;
#ifdef Z72_CARD_DEV_PAIR
    if (packet[0]>=16 && packet[3]>=Z72_DEV_BOOT_STATUS && packet[3]<=Z72_DEV_ROLLBACK &&
        packet[0]==(packet[3]==Z72_DEV_SELECT ? 20u : 16u)) return 1;
    if (packet[0]>=16 && packet[3]>=Z72_DEV_RELEASE_STATUS && packet[3]<=Z72_DEV_RELEASE_CLEAN &&
        packet[0]==(packet[3]==Z72_DEV_RELEASE_STATUS ? 16u :
                    packet[3]==Z72_DEV_RELEASE_INSTALL ? 24u : 20u)) return 1;
#endif
    response(packet,PTP_PARAMETER,2);
    return 0;
}

static int control(u32 context,const u32 *packet)
{
    (void)context;
    u32 action=packet[3];
#ifdef Z72_CARD_DEV_PAIR
    if (action>=Z72_DEV_RELEASE_STATUS) {
        u32 expected=action==Z72_DEV_RELEASE_STATUS ? 0 : packet[4];
        u32 id=action==Z72_DEV_RELEASE_INSTALL ? packet[5] : 0;
        if (action!=Z72_DEV_RELEASE_STATUS &&
            ((upload.phase!=IDLE && upload.phase!=STAGED) ||
             (action==Z72_DEV_RELEASE_INSTALL &&
              (upload.phase!=STAGED || upload.id!=id || upload.staged[0]!=
               (unsigned char)z72_dev_release_drive())) ||
             (action!=Z72_DEV_RELEASE_CLEAN && !z72_restart_ready()))) {
            response(packet,0x2019,2);
        } else if (!z72_dev_release_control(action,expected,id,status)) {
            response(packet,PTP_ERROR,2);
        } else if (send_record(packet) && action==Z72_DEV_RELEASE_RESTART) {
            z72_restart_request();
        }
        return 1;
    }
    if (action==Z72_DEV_RESTART_CHECK || action==Z72_DEV_RESTART) {
        if ((upload.phase!=IDLE && upload.phase!=STAGED) ||
            !z72_dev_boot_control(Z72_DEV_BOOT_STATUS,0,status) ||
            (action==Z72_DEV_RESTART && (packet[4]!=status[3] || (!status[3] && !status[5]))) ||
            !z72_restart_ready()) {
            response(packet,0x2019,2);
            return 1;
        }
        if (send_record(packet) && action==Z72_DEV_RESTART) z72_restart_request();
        return 1;
    }
    if (action>=Z72_DEV_BOOT_STATUS) {
        if (z72_dev_boot_control(action,action==Z72_DEV_SELECT ? packet[4] : 0,status)) send_record(packet);
        else response(packet,PTP_ERROR,2);
        return 1;
    }
#endif
    if (action==ABORT) z72_stage_abort();
    if ((action==BEGIN && !begin(packet)) || (action==VERIFY && !verify())) {
        response(packet,PTP_ERROR,2);
        return 1;
    }
    send_status(packet);
    return 1;
}

static int valid_chunk(const u32 *packet)
{
#ifdef Z72_CARD_DEV_PAIR
    if (file_write.phase) {
        if (packet[0]!=24) return 0;
        u64 offset=((u64)packet[4]<<32)|packet[3];
        return packet[2] && file_write.phase==FILE_WRITING &&
               offset==file_write.offset && packet[5] && packet[5]<=CHUNK &&
               packet[5]<=file_write.size-file_write.offset;
    }
#endif
    return packet[0]==20 && packet[2] && upload.phase==WRITING && packet[3]==upload.offset &&
           packet[4] && packet[4]<=CHUNK && packet[4]<=upload.size-upload.offset;
}

static int buffer(u32 context,const u32 *packet,void **storage,u32 *size)
{
    (void)context;
    if (!valid_chunk(packet)) return 0;
    *storage=NATIVE(0x1063c385u,void *,void)();
    *size=packet[0]==24 ? packet[5] : packet[4];
    pending=packet[2];
    return 1;
}

static int put_prepare(u32 context,const u32 *packet)
{
    (void)context;
    if (valid_chunk(packet) && pending==packet[2]) return 1;
    response(packet,PTP_PARAMETER,0);
    return 0;
}

static int put(u32 context,const u32 *packet)
{
    (void)context;
    if (!valid_chunk(packet) || pending!=packet[2]) {
        response(packet,PTP_PARAMETER,0);
        return 1;
    }
    pending=0;
    u32 size=packet[0]==24 ? packet[5] : packet[4];
    const u32 *data=NATIVE(0x1063c3cdu,const u32 *,void)();
    if (data[0]!=12u+size || data[1]!=((PUT<<16)|2u) || data[2]!=packet[2]) {
        response(packet,PTP_INCOMPLETE,0);
        return 1;
    }
    void *bytes=NATIVE(0x1063c385u,void *,void)();
    invalidate(bytes,size);
    for (u32 i=0;i<size;++i) read_buffer[i]=((const volatile unsigned char *)bytes)[i];
    publish(read_buffer,size);
    struct { u32 kind; void *data; u32 size; } request={1,read_buffer,size};
    u32 actual=0;
    int writer=upload.writer;
#ifdef Z72_CARD_DEV_PAIR
    if (packet[0]==24) {
        if (!file_target_ready(file_write.path)) {
            z72_stage_abort();
            response(packet,0x2019,0);
            return 1;
        }
        writer=file_write.writer;
    }
#endif
    if (NATIVE(0x105bea79u,u32,int,void *,u32,u32 *)(writer,&request,size,&actual) || actual!=size) {
        z72_stage_abort();
        response(packet,PTP_ERROR,0);
        return 1;
    }
#ifdef Z72_CARD_DEV_PAIR
    if (packet[0]==24) file_write.offset+=size;
    else
#endif
        upload.offset+=size;
    response(packet,PTP_OK,0);
    return 1;
}

struct operation {
    u32 opcode,phase,context;
    int (*buffer)(u32,const u32 *,void **,u32 *);
    int (*prepare)(u32,const u32 *);
    int (*execute)(u32,const u32 *);
    u32 init;
};
#ifdef Z72_CARD_DEV_PAIR
static int files_prepare(u32 context,const u32 *packet)
{
    (void)context;
    if (z72_restart_pending() || upload.phase==WRITING || upload.phase==READING) {
        response(packet,0x2019,2);
        return 0;
    }
    if (packet[0]<16) {
        response(packet,PTP_PARAMETER,2);
        return 0;
    }
    const u32 action=packet[3];
    if (file_write.phase && action!=CARD_SLOTS && action!=FILE_VERIFY &&
        action!=FILE_COMMIT && action!=FILE_CANCEL) {
        response(packet,0x2019,2);
        return 0;
    }
    if ((packet[0]==16 && (action==CARD_SLOTS || action==FILE_MKDIR || action==FILE_RENAME_TO ||
                          action==FILE_VERIFY || action==FILE_CANCEL)) ||
        (packet[0]==20 && action==FILE_COMMIT) ||
        (packet[0]==24 && (action==FILE_RENAME_FROM || action==FILE_DELETE)) ||
        (packet[0]==32 && action==FILE_BEGIN) ||
        (packet[0]==32 && packet[3]==PATH_PART && packet[4]<=sizeof(remote_path)-12) ||
        (packet[0]==28 && packet[3]==FILE_RANGE && packet[6]<=FILE_CHUNK) ||
        (packet[0]==28 && packet[3]==DIRECTORY && !packet[5] && !packet[6])) return 1;
    response(packet,PTP_PARAMETER,2);
    return 0;
}

static int files_execute(u32 context,const u32 *packet)
{
    (void)context;
    _Static_assert(sizeof(struct log_reply)<=sizeof(read_buffer),"USB file reply buffer");
    struct log_reply *out=(void *)read_buffer;
    for (u32 i=0;i<64;++i) read_buffer[i]=0;
    out->magic=0x4c44375au;
    out->version=1;
    out->action=packet[3];
    out->index=packet[0]>=20 ? packet[4] : 0;
    if (out->action==CARD_SLOTS) {
        out->total=(z72_ready_drive(Z72_CARD_CFB) ? 1u : 0u) |
                   (z72_ready_drive(Z72_CARD_SD) ? 2u : 0u);
        out->offset=1; /* The loader also implements file mutations. */
    } else if (out->action>=FILE_MKDIR) {
        out->status=modify_file(packet,out);
    } else {
        int card_ready=out->action==PATH_PART || (card_path() &&
            z72_ready_drive(remote_path[0]=='B' ? Z72_CARD_SD : Z72_CARD_CFB));
        out->status=card_ready ? file_request(packet,out) : LOG_ABSENT;
    }
    u32 bytes=64+(out->status ? 0 : out->count);
    publish(out,bytes);
    struct { u32 size; const void *data; } part={bytes,out};
    int sent=NATIVE(0x1063c5fdu,int,const u32 *,const void *,u32,u32)(packet,&part,1,2000);
    response(packet,sent ? PTP_OK : PTP_INCOMPLETE,sent ? 0 : 1);
    return 1;
}

static const struct operation files_op={CARD_FILES,1,0,0,files_prepare,files_execute,0};
#endif
static const struct operation control_op={CONTROL,1,0,0,control_prepare,control,0};
static const struct operation put_op={PUT,0,0,buffer,put_prepare,put,0};

static void receive(void *task,u32 events)
{
    if (events&0x10182u) z72_stage_abort();
#ifdef Z72_CARD_DEV_PAIR
    if (!z72_dev_usb_active()) {
        NATIVE(RECEIVE_NATIVE,void,void *,u32)(task,events);
        return;
    }
#endif
    const volatile u32 *packet=(const void *)SAVED_COMMAND;
    int ours=(events&8u) && pending && WORD(PTP_TRANSPORT)==PTP_USB &&
             packet[1]==((PUT<<16)|1u) && packet[2]==pending;
    u32 saved=0;
    if (ours) {
        saved=WORD(TABLE_CACHE);
        WORD(TABLE_CACHE)=(u32)&put_op;
    }
    NATIVE(RECEIVE_NATIVE,void,void *,u32)(task,events);
    if (ours) {
        if (WORD(TABLE_CACHE)==(u32)&put_op) WORD(TABLE_CACHE)=saved;
        pending=0;
    }
}

int z72_stage_install(void)
{
    u32 stock=RECEIVE_NATIVE;
    return __atomic_compare_exchange_n(&WORD(RECEIVE_SLOT),&stock,(u32)receive,0,
                                       __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) || stock==(u32)receive;
}

const void *z72_stage_operation(u32 packet_kind)
{
    if (WORD(RECEIVE_SLOT)!=(u32)receive) return 0;
    if (packet_kind==((CONTROL<<16)|1u)) return &control_op;
    if (packet_kind==((PUT<<16)|1u)) return &put_op;
#ifdef Z72_CARD_DEV_PAIR
    if (packet_kind==((CARD_FILES<<16)|1u)) return &files_op;
#endif
    return 0;
}
