/* SPDX-License-Identifier: MIT */
#include "focus_assist.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))

enum {
    PHASE_WORK=0xb21ade80u, PHASE_FRAME=PHASE_WORK+0x2b8u,
    PHASE_MEASUREMENT=PHASE_WORK+0xfb90u, PHASE_RESIDUAL=0xb1864560u,
    PHASE_INVALID=0x7fffffffu
};
enum { PHASE_WINDOW=5, PHASE_MAX_GAP_MS=100 };

/* Only the AF worker writes these. Readers never wait for the worker. */
static struct {
    u32 session,frame,time,count,next;
    enum mf_direction votes[PHASE_WINDOW];
} window;
static struct { u32 sequence,session,time,direction; } snapshot;

static void update_direction(u32 session,u32 frame,u32 time,int valid,int residual)
{
    if (!valid || session!=window.session || time-window.time>PHASE_MAX_GAP_MS)
        window.count=window.next=0;
    if (valid && window.count && frame==window.frame) return;
    window.session=session;
    window.frame=frame;
    window.time=time;
    enum mf_direction direction=MF_DIRECTION_NONE;
    if (valid) {
        /* The signed stock residual indicates direction outside the same
         * tolerance used by the native confirmation path. */
        enum mf_direction vote=residual>MF_RANGE_TOLERANCE ? MF_DIRECTION_FARTHER :
            residual<-MF_RANGE_TOLERANCE ? MF_DIRECTION_NEARER : MF_DIRECTION_NONE;
        window.votes[window.next]=vote;
        window.next=(window.next+1u)%PHASE_WINDOW;
        if (window.count<PHASE_WINDOW) ++window.count;
        if (vote!=MF_DIRECTION_NONE && window.count==PHASE_WINDOW) {
            u32 agreeing=0;
            for (u32 i=0;i<PHASE_WINDOW;++i) agreeing+=window.votes[i]==vote;
            if (agreeing>=PHASE_WINDOW-1u) direction=vote;
        }
    }
    u32 seq=__atomic_add_fetch(&snapshot.sequence,1,__ATOMIC_ACQ_REL);
    __atomic_store_n(&snapshot.session,session,__ATOMIC_RELAXED);
    __atomic_store_n(&snapshot.time,time,__ATOMIC_RELAXED);
    __atomic_store_n(&snapshot.direction,direction,__ATOMIC_RELAXED);
    __atomic_store_n(&snapshot.sequence,seq+1u,__ATOMIC_RELEASE);
}

enum mf_direction mf_phase_direction(u32 session,u32 time)
{
    if (!session || mf_range_session(time)!=session || mf_rangefinder_confirmed(time))
        return MF_DIRECTION_NONE;
    u32 seq=__atomic_load_n(&snapshot.sequence,__ATOMIC_ACQUIRE);
    u32 owner=__atomic_load_n(&snapshot.session,__ATOMIC_RELAXED);
    u32 stamp=__atomic_load_n(&snapshot.time,__ATOMIC_RELAXED);
    u32 direction=__atomic_load_n(&snapshot.direction,__ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if ((seq&1u) || seq!=__atomic_load_n(&snapshot.sequence,__ATOMIC_RELAXED) ||
        owner!=session || time-stamp>PHASE_MAX_GAP_MS) return MF_DIRECTION_NONE;
    return direction;
}

static u32 phase_hook(u32 arg,u32 measurement,u32 result_buffer,u32 scratch)
{
    u32 (*native)(u32,u32,u32,u32)=(void *)0x1025f599u;
    u32 session=mf_session();
    if (!session || !mf_rangefinder_enabled() || measurement!=PHASE_MEASUREMENT)
        return native(arg,measurement,result_buffer,scratch);
    u32 frame=WORD(PHASE_FRAME),raw=WORD(measurement+4u);
    u32 result=native(arg,measurement,result_buffer,scratch);
    u32 residual=WORD(PHASE_RESIDUAL);
    int valid=frame==WORD(PHASE_FRAME) && !result && raw!=PHASE_INVALID && residual!=PHASE_INVALID;
    if (mf_session()==session) {
        u32 time=((u32 (*)(void))0x1062e59du)();
        update_direction(session,frame,time,valid && mf_range_session(time)==session,(int)residual);
    }
    return result;
}

enum z72_inline_result mf_phase_install(void)
{
    static const struct z72_inline_site site={
        .site=0x10260522u,.original=0xf839f7ffu,.continuation=0xd17e2800u,.island=0x100ffd78u
    };
    return z72_inline_call_install(&site,(u32)phase_hook);
}
