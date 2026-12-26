/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_FIXED_PARALLEL_H
#define Z72_BIRD_FIXED_PARALLEL_H

enum { BIRD_LAYER_IDLE,BIRD_LAYER_READY,BIRD_LAYER_JOINED };
static u32 bird_assist_enabled;
#ifdef Z72_SUBJECT_AF_SLAVE
static int bird_assist_id;
#else
static u32 bird_assist_event;
#endif
#ifdef Z72_BIRD_S4
static struct z72_subject_af_work bird_work;

static inline u32 bird_core_mask(void)
{
    u32 mpidr;
    __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(mpidr));
    return 1u<<(mpidr&3u);
}

#endif
static _Alignas(64) struct {
    const int16_t *src;
    int16_t *dst;
    const struct bird_fixed_layer *layer;
    unsigned width,height,rows,next,state;
    int relu;
} bird_layer_job;

#ifdef Z72_BIRD_S4
static u32 bird_join_timeout;

static int bird_work_begin(void)
{
    /* After a late join the helper still owns its buffers and work counters.
     * Resume serial inference only after its release store. */
    if (bird_layer_aborted && LOAD(bird_layer_job.state)!=BIRD_LAYER_IDLE) return 0;
    bird_layer_aborted=0;
    bird_work=(struct z72_subject_af_work){.tag=Z72_BIRD_WORK_TAG,.core_mask=bird_core_mask()};
    return 1;
}
#endif

static unsigned bird_layer_run(void)
{
    for (unsigned done=0;;++done) {
        unsigned row=__atomic_fetch_add(&bird_layer_job.next,1u,__ATOMIC_RELAXED);
        if (row>=bird_layer_job.rows) return done;
        bird_fixed_conv_rows(bird_layer_job.src,bird_layer_job.dst,bird_layer_job.width,
            bird_layer_job.height,bird_layer_job.layer,bird_layer_job.relu,row,row+1u);
    }
}

#ifdef Z72_SUBJECT_AF_SLAVE
static void bird_assist_worker(void)
#else
static void bird_assist_worker(void *unused)
#endif
{
#ifndef Z72_SUBJECT_AF_SLAVE
    (void)unused;
#endif
    for (;;) {
#ifdef Z72_SUBJECT_AF_SLAVE
        /* tk_slp_tsk consumes a pending wakeup even if the request arrived first. */
        if (NATIVE(0x1003edd0u,int,int)(-1)<0) {
            NATIVE(0x10036009u,int,u32)(5u);
            continue;
        }
#else
        u32 events=0;
        if (NATIVE(0x10361117u,int,u32 *,u32,u32 *,u32)(&bird_assist_event,1u,&events,1000u))
            NATIVE(0x103610d3u,void,u32 *,u32)(&bird_assist_event,1u);
        else {
            NATIVE(0x103dc539u,void,u32)(5u);
            continue;
        }
#endif
        u32 state=BIRD_LAYER_READY;
        if (__atomic_compare_exchange_n(&bird_layer_job.state,&state,BIRD_LAYER_JOINED,0,
                                         __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
#ifdef Z72_BIRD_S4
            unsigned done=bird_layer_run();
            if (done) {
                bird_work.assisted+=done;
                bird_work.core_mask|=bird_core_mask();
            }
#else
            bird_layer_run();
#endif
            STORE(bird_layer_job.state,BIRD_LAYER_IDLE);
        }
    }
}

static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                               const struct bird_fixed_layer *layer,int relu)
{
    unsigned shift=layer->stride-1u,rows=height>>shift;
    unsigned products=(width>>shift)*rows*layer->out*(layer->depthwise ? 9u : layer->in*layer->kernel*layer->kernel);
    /* The compressed context layers have fewer rows. Avoid waking the second
     * worker for tiny layers, but include the full-frame depthwise passes. */
    unsigned cutoff=layer->depthwise ? 80000u : 110000u;
#ifdef Z72_BIRD_S4
    if (bird_layer_aborted) return 1;
    if (LOAD(bird_join_timeout)) return 0;
    if (products>=cutoff) bird_work.rows+=rows;
#endif
    if (!LOAD(bird_assist_enabled) || products<cutoff) return 0;
    bird_layer_job.src=src;
    bird_layer_job.dst=dst;
    bird_layer_job.layer=layer;
    bird_layer_job.width=width;
    bird_layer_job.height=height;
    bird_layer_job.rows=rows;
    bird_layer_job.relu=relu;
    STORE(bird_layer_job.next,0);
    STORE(bird_layer_job.state,BIRD_LAYER_READY);
#ifdef Z72_SUBJECT_AF_SLAVE
    NATIVE(0x1003f000u,int,int)(bird_assist_id);
#else
    NATIVE(0x103610cdu,void,u32 *,u32)(&bird_assist_event,1u);
#endif
    bird_layer_run();
    u32 state=BIRD_LAYER_READY;
    if (!__atomic_compare_exchange_n(&bird_layer_job.state,&state,BIRD_LAYER_IDLE,0,
                                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        /* A helper which claimed a row must finish before either buffer is reused. */
#ifdef Z72_BIRD_S4
        unsigned waits=0;
#endif
        while (LOAD(bird_layer_job.state)==BIRD_LAYER_JOINED) {
#ifdef Z72_BIRD_S4
            if (waits++==32u) {
                STORE(bird_join_timeout,1);
                bird_layer_aborted=1;
                break;
            }
#endif
#ifdef Z72_SUBJECT_AF_SLAVE
            NATIVE(0x10036009u,int,u32)(1u);
#else
            NATIVE(0x103dc539u,void,u32)(1u);
#endif
        }
    }
    return 1;
}
#endif
