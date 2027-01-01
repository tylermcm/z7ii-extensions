/* SPDX-License-Identifier: MIT */
#include "usb_ptp.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
enum { COMMAND_SLOT=0xb188b778u, COMMAND_NATIVE=0x10463a41u, TABLE_CACHE=0xb2a4e220u,
       TRANSPORT=0xb18118b4u, USB=0xb1811968u };
static const struct z72_ptp_operation *clients[Z72_PTP_CLIENTS];

static void command(void *task,u32 events)
{
    const u32 *packet=0;
    if ((events&8u) && WORD(TRANSPORT)==USB)
        packet=((const u32 *(*)(void))0x1063c3c9u)();
    u32 entry=0;
    for (u32 i=0;i<Z72_PTP_CLIENTS;++i) {
        const struct z72_ptp_operation *op=__atomic_load_n(&clients[i],__ATOMIC_ACQUIRE);
        if (!op) continue;
        if (op->disconnect && ((events&0x10182u) || (packet && (packet[1]>>16)==0x1003u)))
            op->disconnect();
        if (packet && packet[1]==((op->opcode<<16)|1u) && (!op->active || op->active()))
            entry=(u32)op;
    }
    /* Preserve native session/transaction validation and the card manager's outer handler. */
    u32 saved=WORD(TABLE_CACHE);
    if (entry) WORD(TABLE_CACHE)=entry;
    ((void (*)(void *,u32))COMMAND_NATIVE)(task,events);
    if (entry && WORD(TABLE_CACHE)==entry) WORD(TABLE_CACHE)=saved;
}

int z72_ptp_register(u32 slot,const struct z72_ptp_operation *op)
{
    if (__atomic_load_n(&clients[slot],__ATOMIC_ACQUIRE)==op) return 1;
    u32 stock=COMMAND_NATIVE;
    if (!__atomic_compare_exchange_n(&WORD(COMMAND_SLOT),&stock,(u32)command,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) && stock!=(u32)command) return 0;
    __atomic_store_n(&clients[slot],op,__ATOMIC_RELEASE);
    return 1;
}
