/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_JOINT_PARALLEL_H
#define PORTRAIT_JOINT_PARALLEL_H
#include "subject_af_slave_task.h"

#define JOINT_CALL(addr,result,...) ((result (*)(__VA_ARGS__))(addr))
#define JOINT_READ(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define JOINT_WRITE(a,v) __atomic_store_n(&(a),(v),__ATOMIC_RELEASE)

enum { JOINT_IDLE, JOINT_READY, JOINT_JOINED };
static struct z72_subject_af_work joint_work;
static int helper_id;
static unsigned attempted,disabled;
static _Alignas(64) struct {
    const int16_t *src;
    int16_t *dst;
    unsigned layer,w,rows,next,state;
} joint_job;

static unsigned joint_core(void)
{
    unsigned id;
    __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(id));
    return 1u<<(id&3u);
}

/* Adjust both padded base pointers, keeping the original receptive field across row boundaries. */
static unsigned joint_rows(void)
{
    unsigned i=joint_job.layer,w=joint_job.w;
    /* FPN passes address their own workspace instead of the backbone buffers. */
    const struct face_layer *l=i<FPN_FUSE ? &face_layers[i] : 0;
    unsigned in_step=l ? l->stride*(w+2)*l->inputs : 0;
    unsigned out_step=l ? ((w>>(l->stride-1))+2)*l->outputs : 0;
    for (unsigned done=0;;++done) {
        unsigned y=__atomic_fetch_add(&joint_job.next,1u,__ATOMIC_RELAXED);
        if (y>=joint_job.rows) return done;
        if (l) portrait_conv(i,l,joint_job.src+y*in_step,w,l->stride,joint_job.dst+y*out_step);
        else fpn_row(i,y);
    }
}

static void joint_helper(void)
{
    for (;;) {
        if (JOINT_CALL(0x1003edd0u,int,int)(-1)<0) {
            JOINT_CALL(0x10036009u,int,unsigned)(5u);
            continue;
        }
        unsigned expected=JOINT_READY;
        if (__atomic_compare_exchange_n(&joint_job.state,&expected,JOINT_JOINED,0,
                                       __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
            unsigned count=joint_rows();
            if (count) {
                joint_work.assisted+=count;
                joint_work.core_mask|=joint_core();
            }
            JOINT_WRITE(joint_job.state,JOINT_IDLE);
        }
    }
}

static int joint_begin(void)
{
    static const struct z72_af_slave_task task=Z72_AF_SLAVE_TASK(joint_helper,1);
    /* A late helper owns the input/output pair until its release store. */
    if (JOINT_READ(joint_job.state)!=JOINT_IDLE) return 0;
    if (!attempted) {
        attempted=1;
        helper_id=JOINT_CALL(0x1003bc3cu,int,const void *)(&task);
        if (helper_id<=0 || JOINT_CALL(0x1003c2f0u,int,int,unsigned)(helper_id,0)<0) disabled=1;
    }
    joint_work=(struct z72_subject_af_work){.tag=PORTRAIT_TAG,.core_mask=joint_core()};
    return 1;
}

static int joint_layer(unsigned i,const int16_t *src,unsigned w,unsigned h,int16_t *dst)
{
    const struct face_layer *layer=i<FPN_FUSE ? &face_layers[i] : 0;
    if (disabled) {
        if (layer) portrait_conv(i,layer,src,w,h,dst);
        else for (unsigned y=0;y<h;++y) fpn_row(i,y);
        return 1;
    }
    joint_job.src=src;
    joint_job.dst=dst;
    joint_job.layer=i;
    joint_job.w=w;
    joint_job.rows=layer ? h>>(layer->stride-1) : h;
    joint_work.rows+=joint_job.rows;
    JOINT_WRITE(joint_job.next,0);
    JOINT_WRITE(joint_job.state,JOINT_READY);
    JOINT_CALL(0x1003f000u,int,int)(helper_id);
    joint_rows();
    unsigned expected=JOINT_READY;
    if (!__atomic_compare_exchange_n(&joint_job.state,&expected,JOINT_IDLE,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        for (unsigned n=0;JOINT_READ(joint_job.state)==JOINT_JOINED;++n) {
            if (n==32) {
                disabled=1;
                return 0;
            }
            JOINT_CALL(0x10036009u,int,unsigned)(1u);
        }
    }
    return 1;
}
#endif
