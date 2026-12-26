/* SPDX-License-Identifier: MIT */
#include "slave.h"
#include "slave_peer.h"
#define Z72_STYLE_ON_SLAVE
#include "isp_peer.h"

typedef uint32_t u32;
#define WORD(a) (*(volatile u32 *)(a))
#include "isp_slave_workers.h"

#ifdef Z72_ISP_SLAVE_SERVICE
struct isp_peer z72_isp_slave_mailbox;
#else
static struct isp_peer z72_isp_slave_mailbox;
__attribute__((used,section(".z72_peer"))) static const struct z72_slave_peer_header peer={
    ISP_PEER_PROTOCOL,ISP_PEER_VERSION,sizeof(z72_isp_slave_mailbox),&z72_isp_slave_mailbox
};
#endif

/* A native task serializes each physical ISP target. */
struct isp_capture_work {
    struct z72_style_state originals;
    struct z72_style_transaction transaction;
    struct isp_peer_selection selection[2];
    u32 generation,current;
};
static struct isp_capture_work work[2];

static int snapshot(struct isp_capture_work *capture)
{
    struct isp_peer *shared=&z72_isp_slave_mailbox;
    for (u32 attempt=0;attempt<2u;++attempt) {
        z72_slave_peer_invalidate(&shared->generation,sizeof(shared->generation));
        u32 generation=__atomic_load_n(&shared->generation,__ATOMIC_ACQUIRE);
        if (generation==capture->generation) return 1;
        u32 next=capture->current^1u;
        struct isp_peer_selection *source=&shared->selection[generation&1u];
        z72_slave_peer_invalidate(source,sizeof(*source));
        z72_style_copy(&capture->selection[next],source,sizeof(*source));
        z72_slave_peer_invalidate(&shared->generation,sizeof(shared->generation));
        /* Two consecutive publications can reuse this shared slot. Commit
         * the private copy only while its generation is still advertised. */
        if (__atomic_load_n(&shared->generation,__ATOMIC_ACQUIRE)==generation) {
            capture->generation=generation;
            capture->current=next;
            return 1;
        }
    }
    return 0;
}

static int photo_target(u32 handle,const u32 *root)
{
    u32 address=(u32)root;
    if (!z72_style_ram(handle,8u) || (address!=0xc16a4704u && address!=0xc16a4fecu)) return -1;
    u32 target=*(const volatile unsigned char *)(handle+4u);
    if (target>=2u || handle!=WORD(0xc10079e0u+4u*target) || (target==1u && root[51])) return -1;
    /* The full-image still action at 0x1012ca38 supplies its own picture
     * parameters at settings +0x694. The live graph may use the same worker. */
    u32 context=WORD(ISP_STILL_INPUT+0x380u);
    if (!z72_style_ram(context,0x4f8u)) return -1;
    u32 settings=WORD(context+0x4f4u);
    if (!z72_style_ram(settings,0x6a0u) || root[0]!=settings+0x694u ||
        root[0]!=WORD(ISP_STILL_INPUT+0x35cu)) return -1;
    return (int)target;
}

static u32 apply(u32 handle,const u32 *root,u32 a,u32 b)
{
    u32 (*native)(u32,const u32 *,u32,u32)=(void *)ISP_NATIVE;
    int target=photo_target(handle,root);
    if (target<0) return native(handle,root,a,b);
    struct isp_peer *shared=&z72_isp_slave_mailbox;
    struct z72_isp_capture_stats *stats=&shared->capture.stats;
    struct isp_capture_work *capture=&work[target];
    int current=snapshot(capture);
    const struct isp_peer_selection *selection=&capture->selection[capture->current];
    int active=selection->enabled!=0;
    struct z72_style_state *originals=&capture->originals;
    if (!active && !originals->rgb_modified && !originals->cpxs_modified && !originals->tone_modified) {
        /* An untracked stock upload supersedes any cached gain pair. */
        if (root[30]) originals->tone_valid=0;
        if (!current) {
            __atomic_add_fetch(&stats->deferred[target],1,__ATOMIC_RELAXED);
            z72_slave_peer_clean(&shared->capture,sizeof(shared->capture));
        }
        return native(handle,root,a,b);
    }
    struct z72_style_transaction *transaction=&capture->transaction;
    int prepared=z72_style_prepare_with_limit(originals,transaction,root,&selection->style,active,
                                               selection->chroma,selection->limit_paired);
    u32 result=native(handle,prepared==1 ? transaction->root : root,a,b);
    if (!result && prepared>=0) {
        z72_style_commit(originals,transaction);
        if (transaction->applied) __atomic_add_fetch(&stats->applied[target],1,__ATOMIC_RELAXED);
        if (transaction->restored) __atomic_add_fetch(&stats->restored[target],1,__ATOMIC_RELAXED);
    }
    if (!current || (active && (prepared<0 || transaction->deferred || result)))
        __atomic_add_fetch(&stats->deferred[target],1,__ATOMIC_RELAXED);
    z72_slave_peer_clean(&shared->capture,sizeof(shared->capture));
    return result;
}

int z72_isp_slave_start(void)
{
    struct isp_peer *shared=&z72_isp_slave_mailbox;
    if (!prepare_workers((u32)apply)) return 0;
    z72_slave_peer_clean(shared,sizeof(*shared));
    for (u32 i=0;i<sizeof(worker_slot)/sizeof(*worker_slot);++i) {
        u32 slot=worker_slot[i];
        __atomic_store_n((u32 *)slot,(u32)worker_code[i]|1u,__ATOMIC_RELEASE);
        z72_slave_peer_clean((const void *)(slot&~31u),32u);
    }
    __atomic_store_n(&shared->capture.ready,ISP_PEER_READY,__ATOMIC_RELEASE);
    z72_slave_peer_clean(&shared->capture,sizeof(shared->capture));
    return 1;
}

#ifndef Z72_ISP_SLAVE_SERVICE
u32 z72_main(const struct z72_slave_api *api)
{
    if (!api || api->abi!=Z72_SLAVE_ABI || api->size<sizeof(*api) || api->target!=Z72_SLAVE_TARGET) return 1;
    z72_slave_peer_clean(&peer,sizeof(peer));
    return !z72_isp_slave_start();
}
#endif
