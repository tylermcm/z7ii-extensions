/* SPDX-License-Identifier: MIT */
#include "menu.h"
#include "debug.h"
#include "host_version.h"
#include "native_task.h"
#include "slave_peer.h"

typedef z72_u32 u32;
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,b) __atomic_store_n(&(a),b,__ATOMIC_RELEASE)

enum {
    PTP_OPCODE=0x94e3, PTP_OK=0x2001, PTP_INCOMPLETE=0x2007, PTP_PARAMETER=0x201d,
    PTP_COMMAND_SLOT=0xb188b778u, PTP_COMMAND_NATIVE=0x10463a41u,
    PTP_TABLE_CACHE=0xb2a4e220u, PTP_TRANSPORT=0xb18118b4u, PTP_USB=0xb1811968u,
    STATUS=0, ATTACH, ADVANCE, DETACH, READ_IMAGE
};

static struct z72_menu_storage menu;
static _Alignas(4) unsigned char task_descriptor[28];
static u32 task_control[8], task_attempted, task_ready;
static u32 main_ticket, last_poll, snapshot_lock, snapshot_ticket;
static struct debug_sample snapshot;
static u32 next_ticket, heartbeat;
static u32 command_chain;
static int command_installed;
/* Only the PTP task changes the selected engine and its session ticket. */
static struct {
    u32 engine,ticket;
    struct debug_mailbox *peer;
} session;

struct debug_target {
    u32 base,end,counter_address;
    struct debug_mailbox *peer;
};

/* Only the PTP task writes and sends this buffer. */
static _Alignas(64) struct debug_response {
    u32 magic,version,engine,base,image_end,ticket,counter_address;
    struct debug_sample sample;
} response;
_Static_assert(__builtin_offsetof(struct debug_response,sample.regs)==9u*sizeof(u32),"USB snapshot layout");

static u32 now(void)
{
    return NATIVE(0x1062e59du,u32,void)();
}

void z72_debug_sleep(u32 ms)
{
    NATIVE(0x103dc539u,void,u32)(ms);
}

u32 z72_debug_request(void)
{
    u32 ticket=LOAD(main_ticket);
    if (!ticket) return 0;
    u32 refreshed=LOAD(last_poll);
    return now()-refreshed<DEBUG_LEASE_MS ? ticket : 0;
}

void z72_debug_publish(u32 ticket,const struct debug_sample *sample)
{
    while (__atomic_exchange_n(&snapshot_lock,1,__ATOMIC_ACQUIRE)) {
        if (z72_debug_request()!=ticket) return;
        z72_debug_sleep(1);
    }
    debug_copy(&snapshot,sample,debug_sample_bytes(sample->stack_bytes));
    snapshot_ticket=ticket;
    STORE(snapshot_lock,0);
}

static void worker(void *unused)
{
    (void)unused;
    z72_debug_worker();
}

static void slave_target(struct debug_target *target)
{
    const volatile struct z72_slave_peer_header *header=z72_slave_peer_image();
    if (!header) return;
    z72_slave_peer_invalidate(header,sizeof(*header));
    if (header->protocol!=DEBUG_MAGIC || header->version!=DEBUG_VERSION ||
        header->bytes!=sizeof(struct debug_mailbox)) return;
    u32 local=(u32)header->mailbox;
    struct debug_mailbox *peer=z72_slave_peer_alias(local,sizeof(*peer));
    u32 offset=(u32)peer-(u32)header;
    if (!peer || offset<64u || offset>Z72_SLAVE_MAX_IMAGE-sizeof(*peer)) return;

    z72_slave_peer_invalidate(&peer->info,sizeof(peer->info));
    const volatile struct debug_mailbox *remote=peer;
    u32 base=local-offset,end=remote->info.image_end,counter=remote->info.counter_address;
    if (end<=base || end>local || counter<end || counter-base>Z72_SLAVE_MAX_IMAGE-sizeof(u32)) return;
    target->base=base;
    target->end=end;
    target->counter_address=counter;
    target->peer=peer;
}

static void slave_request(struct debug_mailbox *peer,u32 ticket)
{
    peer->request.heartbeat=++heartbeat;
    peer->request.ticket=ticket;
    z72_slave_peer_clean(&peer->request,sizeof(peer->request));
}

static void detach(struct debug_mailbox *published)
{
    if (session.peer && session.peer==published) slave_request(published,0);
    session.peer=0;
    session.ticket=0;
    STORE(main_ticket,0);
}

static void disconnect(void)
{
    struct debug_target slave={0};
    if (session.peer) slave_target(&slave);
    detach(slave.peer);
}

static u32 copy_sample(void)
{
    if (session.peer) {
        struct debug_mailbox *peer=session.peer;
        z72_slave_peer_invalidate(&peer->reply_ticket,sizeof(peer->reply_ticket));
        if (peer->reply_ticket!=session.ticket) return 0;
        z72_slave_peer_invalidate(&peer->sample,sizeof(peer->sample));
        u32 bytes=((const volatile struct debug_mailbox *)peer)->sample.stack_bytes;
        if (bytes>DEBUG_STACK_BYTES) return 0;
        debug_copy(&response.sample,&peer->sample,debug_sample_bytes(bytes));
        return session.ticket;
    }
    if (__atomic_exchange_n(&snapshot_lock,1,__ATOMIC_ACQUIRE)) return 0;
    u32 ticket=snapshot_ticket==session.ticket ? snapshot_ticket : 0;
    if (ticket) debug_copy(&response.sample,&snapshot,debug_sample_bytes(snapshot.stack_bytes));
    STORE(snapshot_lock,0);
    return ticket;
}

static void reply(const u32 *packet,u32 code,u32 phase)
{
    NATIVE(0x1063c4fdu,void,const u32 *,u32,u32,const void *,u32)(packet,code,0,0,phase);
}

static void send(const u32 *packet,u32 bytes)
{
    for (u32 offset=0;offset<bytes;offset+=32) {
        const unsigned char *line=(const unsigned char *)&response+offset;
        __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
    struct { u32 bytes; const void *data; } part={bytes,&response};
    int sent=NATIVE(0x1063c5fdu,int,const u32 *,const void *,u32,u32)(packet,&part,1,2000);
    if (!sent) disconnect();
    reply(packet,sent ? PTP_OK : PTP_INCOMPLETE,sent ? 0 : 1);
}

static int prepare(u32 context,const u32 *packet)
{
    (void)context;
    if (packet[0]>=20 && packet[4]<DEBUG_ENGINE_COUNT) {
        if (packet[3]<=DETACH && packet[0]==(packet[3]==ADVANCE ? 24u : 20u)) return 1;
        if (packet[3]==READ_IMAGE && packet[0]==28 && packet[6] && packet[6]<=DEBUG_IMAGE_READ_BYTES) return 1;
    }
    reply(packet,PTP_PARAMETER,2);
    return 0;
}

static int execute(u32 context,const u32 *packet)
{
    (void)context;
    u32 action=packet[3],engine=packet[4],tick=now();
    struct debug_target slave={0};
    if (engine==DEBUG_SLAVE || session.peer) slave_target(&slave);
    if (session.ticket && (tick-LOAD(last_poll)>=DEBUG_LEASE_MS || (session.peer && session.peer!=slave.peer))) {
        detach(slave.peer);
    }
    const struct debug_target main={(u32)__module_base,(u32)__image_end,(u32)&debug_counter,0};
    const struct debug_target *target=engine==DEBUG_SLAVE ? &slave : &main;
    int selected=session.ticket && engine==session.engine;

    if (action==READ_IMAGE) {
        u32 address=packet[5],bytes=packet[6];
        if (!selected || address<target->base || address>=target->end || bytes>target->end-address) {
            reply(packet,PTP_PARAMETER,2);
        } else {
            STORE(last_poll,tick);
            const void *source=(const void *)address;
            if (target->peer) {
                slave_request(target->peer,session.ticket);
                u32 alias=Z72_SLAVE_ALIAS+address-Z72_SLAVE_RAM;
                u32 line=alias&~31u;
                z72_slave_peer_invalidate((const void *)line,bytes+alias-line);
                source=(const void *)alias;
            }
            debug_copy(&response,source,bytes);
            send(packet,bytes);
        }
        return 1;
    }

    if (action==ATTACH && target->base) {
        detach(slave.peer);
        session.engine=engine;
        session.peer=target->peer;
        selected=1;
    } else if (action==DETACH && selected) {
        detach(slave.peer);
        selected=0;
    }
    if (selected && (action==ATTACH || (action==ADVANCE && packet[5]==session.ticket))) {
        if (++next_ticket==0) ++next_ticket;
        session.ticket=next_ticket;
    }
    if (selected) {
        STORE(last_poll,tick);
        if (session.peer) slave_request(session.peer,session.ticket);
        else STORE(main_ticket,session.ticket);
    }

    response.magic=DEBUG_MAGIC;
    response.version=DEBUG_VERSION;
    response.engine=engine;
    response.base=target->base;
    response.image_end=target->end;
    response.counter_address=target->counter_address;
    response.ticket=selected ? copy_sample() : 0;
    u32 bytes=__builtin_offsetof(struct debug_response,sample.regs);
    if (response.ticket) bytes+=sizeof(response.sample.regs)+response.sample.stack_bytes;
    else {
        response.sample.stack_bytes=0;
        response.sample.counter_value=0;
    }
    send(packet,bytes);
    return 1;
}

static const struct {
    u32 opcode,phase,context,before;
    int (*prepare)(u32,const u32 *);
    int (*execute)(u32,const u32 *);
    u32 init;
} operation={PTP_OPCODE,1,0,0,prepare,execute,0};

static void command(void *task,u32 events)
{
    int usb=WORD(PTP_TRANSPORT)==PTP_USB;
    const u32 *packet=0;
    if (usb && (events&8u)) packet=NATIVE(0x1063c3c9u,const u32 *,void)();
    if (!usb || (events&0x10182u) || (packet && packet[1]==((0x1003u<<16)|1u))) {
        disconnect();
    }
    const void *entry=0;
    if (packet && packet[1]==((PTP_OPCODE<<16)|1u)) entry=&operation;
    u32 saved=0;
    if (entry) {
        saved=WORD(PTP_TABLE_CACHE);
        WORD(PTP_TABLE_CACHE)=(u32)entry;
    }
    NATIVE(entry ? PTP_COMMAND_NATIVE : command_chain,void,void *,u32)(task,events);
    if (entry && WORD(PTP_TABLE_CACHE)==(u32)entry) WORD(PTP_TABLE_CACHE)=saved;
}

static u32 enable(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    const unsigned char *original=z72_native_task_template();
    if (original && !task_attempted) {
        task_attempted=1;
        task_ready=z72_native_task_start(original,task_descriptor,task_control,worker,1);
    }
    u32 previous=WORD(PTP_COMMAND_SLOT);
    if (task_ready && previous && !command_installed) {
        command_chain=previous;
        command_installed=__atomic_compare_exchange_n(&WORD(PTP_COMMAND_SLOT),&previous,(u32)command,0,
                                                        __ATOMIC_RELEASE,__ATOMIC_RELAXED);
    }
    const char *label=command_installed ? "USB GDB: Ready" : "USB GDB: Unavailable";
    z72_menu_set_label(0,label);
    return 0;
}

u32 z72_main(const struct z72_api *api)
{
    if (api->abi!=Z72_ABI || api->size<sizeof(*api) || api->target!=Z72_TARGET ||
        z72_host_detect()!=Z72_HOST_R5) return 1;
    const struct z72_menu_row item={"USB GDB: Enable",enable,0xd7u};
    if (z72_menu_prepare_groups(&menu,&item,1,1)) return 1;
    z72_menu_publish_rows(&menu,1);
    return 0;
}
