/* SPDX-License-Identifier: MIT */
#include "slave.h"
#include "slave_peer.h"
#include "subject_af_peer.h"

typedef z72_slave_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

static struct z72_subject_af_mailbox mailbox;
#ifdef Z72_BIRD_S4
const struct z72_subject_af_peer_request *z72_subject_af_request(void)
{
    return &mailbox.request;
}

void z72_subject_af_report_work(const struct z72_subject_af_work *work)
{
    mailbox.reply.work=*work;
}
#endif
#ifdef Z72_ISP_SLAVE_SERVICE
#include "../../plugins/live_lut/isp_peer.h"
#include "../../plugins/live_lut/lut_peer.h"
#include "../../plugins/diagnostics/exception.h"
__attribute__((used,section(".z72_peer"))) static const struct z72_isp_peer_directory peer={
    .subject_af={Z72_SUBJECT_AF_PEER_PROTOCOL,Z72_SUBJECT_AF_PEER_VERSION,sizeof(mailbox),&mailbox},
    .marker=ISP_PEER_DIRECTORY_MAGIC,
    .isp={ISP_PEER_PROTOCOL,ISP_PEER_VERSION,sizeof(z72_isp_slave_mailbox),&z72_isp_slave_mailbox},
    .jpeg={LUT_PEER_PROTOCOL,LUT_PEER_VERSION,sizeof(z72_jpeg_mailbox),&z72_jpeg_mailbox},
    .exception_magic=EXCEPTION_MAGIC,.exception=exception_snapshot
};
#else
__attribute__((used,section(".z72_peer"))) static const struct z72_slave_peer_header peer={
    Z72_SUBJECT_AF_PEER_PROTOCOL,Z72_SUBJECT_AF_PEER_VERSION,sizeof(mailbox),&mailbox
};
#endif

static void process_frame(void)
{
    z72_slave_peer_invalidate(&mailbox.request,sizeof(mailbox.request));
    u32 sequence=mailbox.request.sequence;
    if (!sequence || sequence==mailbox.reply.sequence) return;
    u32 model=mailbox.request.model;
    struct z72_subject_af_roi roi=mailbox.request.roi;
    struct z72_subject_af_hit hit={0};
    z72_subject_af_infer *infer=model<Z72_SUBJECT_AF_MODEL_COUNT ? z72_subject_af_slave_models[model] : 0;
    int found=0;
#ifdef Z72_BIRD_S4
    mailbox.reply.work.tag=0;
#endif
    if (infer && roi.left<roi.right && roi.top<roi.bottom &&
        roi.right<=Z72_SUBJECT_AF_WIDTH && roi.bottom<=Z72_SUBJECT_AF_HEIGHT) {
        z72_slave_peer_invalidate(mailbox.pixels,sizeof(mailbox.pixels));
        found=(*infer)(mailbox.pixels,&roi,&hit);
    }
    mailbox.reply.hit=hit;
    mailbox.reply.found=found;
    __asm__ volatile("dmb sy" ::: "memory");
    mailbox.reply.sequence=sequence;
    z72_slave_peer_clean(&mailbox.reply,sizeof(mailbox.reply));
}

static void worker(void)
{
    for (;;) {
        process_frame();
#ifdef Z72_ISP_SLAVE_SERVICE
        z72_jpeg_reserve();
#endif
        CALL(0x10036009u,int,u32)(5u);
    }
}

#ifdef Z72_BIRD_S4
#include "subject_af_slave_task.h"
static const struct z72_af_slave_task task=Z72_AF_SLAVE_TASK(worker,2);
static const struct z72_af_slave_task unbound_task=Z72_AF_SLAVE_TASK(worker,0);
#else
static const struct {
    u32 exinf,attributes;
    void (*entry)(void);
    u32 priority,stack_size,rest[7];
} task={.attributes=0x41,.entry=worker,.priority=80,.stack_size=8192};
#endif

u32 z72_main(const struct z72_slave_api *api)
{
    if (api->abi!=Z72_SLAVE_ABI || api->size<sizeof(*api) || api->target!=Z72_SLAVE_TARGET) return 1;
    z72_slave_peer_clean(&mailbox,sizeof(mailbox));
#ifdef Z72_ISP_SLAVE_SERVICE
    publish_exception();
    z72_isp_slave_start();
    z72_jpeg_start();
#endif
    z72_slave_peer_clean(&peer,sizeof(peer));
    int id=CALL(0x1003bc3cu,int,const void *)(&task);
#ifdef Z72_BIRD_S4
    if (id<0) id=CALL(0x1003bc3cu,int,const void *)(&unbound_task);
#endif
    return id<0 || CALL(0x1003c2f0u,int,int,u32)(id,0)<0;
}
