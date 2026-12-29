/* SPDX-License-Identifier: MIT */
#include "debug.h"
#include "slave.h"
#include "slave_peer.h"
#include "subject_af_slave_task.h"

#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { SLAVE_TICKS_PER_MS=48000 };

static struct debug_mailbox mailbox;
__attribute__((used,section(".z72_peer")))
static const struct z72_slave_peer_header peer={DEBUG_MAGIC,DEBUG_VERSION,sizeof(mailbox),&mailbox};

static uint32_t observed_ticket, observed_heartbeat, refresh_tick, expired_ticket;

static uint32_t tick(void)
{
    uint32_t low,high;
    __asm__ volatile("isb\n\tmrrc p15,0,%0,%1,c14" : "=&r"(low),"=&r"(high) :: "memory");
    return low;
}

uint32_t z72_debug_request(void)
{
    z72_slave_peer_invalidate(&mailbox.request,sizeof(mailbox.request));
    uint32_t ticket=mailbox.request.ticket;
    if (!ticket || ticket==expired_ticket) return 0;
    uint32_t heartbeat=mailbox.request.heartbeat;
    uint32_t now=tick();
    if (ticket!=observed_ticket || heartbeat!=observed_heartbeat) {
        observed_ticket=ticket;
        observed_heartbeat=heartbeat;
        refresh_tick=now;
    }
    if (now-refresh_tick<DEBUG_LEASE_MS*SLAVE_TICKS_PER_MS) return ticket;
    expired_ticket=ticket;
    return 0;
}

void z72_debug_publish(uint32_t ticket,const struct debug_sample *sample)
{
    uint32_t bytes=debug_sample_bytes(sample->stack_bytes);
    debug_copy(&mailbox.sample,sample,bytes);
    z72_slave_peer_clean(&mailbox.sample,bytes);
    mailbox.reply_ticket=ticket;
    z72_slave_peer_clean(&mailbox.reply_ticket,sizeof(mailbox.reply_ticket));
}

void z72_debug_sleep(uint32_t ms)
{
    NATIVE(0x10036009u,int,uint32_t)(ms);
}

uint32_t z72_main(const struct z72_slave_api *api)
{
    if (api->abi!=Z72_SLAVE_ABI || api->size<sizeof(*api) || api->target!=Z72_SLAVE_TARGET) return 1;
    mailbox.info.image_end=(uint32_t)__image_end;
    mailbox.info.counter_address=(uint32_t)&debug_counter;
    z72_slave_peer_clean(&mailbox,sizeof(mailbox));
    z72_slave_peer_clean(&peer,sizeof(peer));
    static const struct z72_af_slave_task task=Z72_AF_SLAVE_TASK(z72_debug_worker,1);
    int id=NATIVE(0x1003bc3cu,int,const void *)(&task);
    return id<=0 || NATIVE(0x1003c2f0u,int,int,uint32_t)(id,0)<0;
}
