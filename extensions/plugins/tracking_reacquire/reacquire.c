/* SPDX-License-Identifier: MIT */
#include "reacquire.h"
#include "../subject_tracking/tracking.h"
#include "display_state.h"
#include "af_mode.h"
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    TRACK_STEP_202=0xb186c5e8u, TRACK_STEP_205=0xb186d7e8u,
    TRACK_STEP_NATIVE=0x102711edu, TRACK_MATCH_NATIVE=0x10367403u,
    TRACK_WORK=0xb23fb970u, TRACK_MATCH_STATUS=0xb18a6d60u,
    TRACK_TEMPLATE_INIT=0xb18a6db0u, TRACK_WEAK_MATCHES=0xb18a6e50u,
    TRACK_REACQUIRE_MS=400, TRACK_RETRY_MS=80
};

/* Owned by the native tracker worker. Coordinates use its input image space. */
static struct {
    z72_u32 session,epoch,model,extent,position,tick,retry_tick;
    unsigned char valid,clean;
} tracking_anchor;

static z72_u32 tracking_position_fits(z72_u32 position,z72_u32 extent,z72_u32 side)
{
    return side && !(position&0x80008000u) && (position&0xffffu)+side<=(extent&0xffffu) &&
        (position>>16)+side<=(extent>>16);
}

/* Run the stock 0x202/0x205 match and delivery once, retaining the matcher's
 * return code (the stock stage returns zero even when the matcher fails). */
static int tracking_match_step(z72_u32 job,z72_u32 use_anchor)
{
    if (WORD(TRACK_WORK+0x18) &&
        !CALL(0x102cb8cbu,z72_u32,z72_u32,z72_u32)(
            job+0x2c,CALL(0x10271115u,z72_u32,z72_u32,z72_u32)(job,7)))
        WORD(TRACK_WORK+0x18)=0;

    z72_u32 previous=WORD(TRACK_WORK+0x44);
    if (use_anchor) WORD(TRACK_WORK+0x44)=tracking_anchor.position;
    int status=CALL(TRACK_MATCH_NATIVE,int,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32)(
        TRACK_WORK,TRACK_WORK+0x3c,TRACK_WORK+0x1c,TRACK_WORK+0x20,
        TRACK_WORK+0x28,TRACK_WORK+0x30);
    if (status && use_anchor) WORD(TRACK_WORK+0x44)=previous;
    WORD(TRACK_WORK+0x40)=WORD(TRACK_WORK+0x44);

    if (!CALL(0x102ed9d3u,z72_u32,void)()) return status;
    z72_u32 frame=WORD(job);
    z72_u32 output=WORD(TRACK_WORK+0x20);
    if (output) CALL(0x102edc29u,void,z72_u32,z72_u32,z72_u32 *)(frame,job+0x88,&output);
    output=WORD(TRACK_WORK+0x28);
    if (WORD(TRACK_WORK+0x1c) && output)
        CALL(0x102edc5bu,void,z72_u32,z72_u32,z72_u32 *)(frame,job+0x88,&output);
    return status;
}

static z72_u32 tracking_reacquire_step(z72_u32 job)
{
    z72_u32 epoch=reacquire_enabled_epoch();
    z72_u32 session=epoch ? subject_tracking_live_session() : 0;
    if (!session || WORD(job+4) || WORD(job+0x80) ||
        !WORD(job+0x180) || WORD(job+0x184) || BYTE(job+0x178)!=6u ||
        (z72_af_selector()!=Z72_AF_MOVIE && !CALL(0x1022cfa7u,z72_u32,z72_u32)(0x58) &&
         !CALL(0x1022cfa7u,z72_u32,z72_u32)(0x5a)) ||
        BYTE(TRACK_TEMPLATE_INIT) || BYTE(TRACK_MATCH_STATUS)>1u ||
        !WORD(TRACK_WORK+0x2a4)) {
        tracking_anchor.valid=tracking_anchor.clean=0;
        return CALL(TRACK_STEP_NATIVE,z72_u32,z72_u32)(job);
    }

    z72_u32 now=CALL(0x1062e59du,z72_u32,void)();
    z72_u32 model=WORD(TRACK_WORK+0x2a4),extent=WORD(TRACK_WORK+0x10);
    if (tracking_anchor.session!=session || tracking_anchor.epoch!=epoch || tracking_anchor.model!=model ||
        tracking_anchor.extent!=extent) {
        tracking_anchor.session=session;
        tracking_anchor.epoch=epoch;
        tracking_anchor.model=model;
        tracking_anchor.extent=extent;
        tracking_anchor.valid=tracking_anchor.clean=0;
    }
    if (tracking_anchor.valid &&
        (now-tracking_anchor.tick>=TRACK_REACQUIRE_MS ||
         !tracking_position_fits(tracking_anchor.position,extent,HALF(TRACK_WORK+0x3c))))
        tracking_anchor.valid=0;

    /* Native status 1 uses a saved rectangle and its own recovery. The weak
     * streak begins earlier, while status is still zero and the seed is used. */
    z72_u32 use_anchor=tracking_anchor.valid && !BYTE(TRACK_MATCH_STATUS) &&
        HALF(TRACK_WEAK_MATCHES) && WORD(TRACK_WORK+0x44)!=tracking_anchor.position &&
        now-tracking_anchor.retry_tick>=TRACK_RETRY_MS;
    if (use_anchor) tracking_anchor.retry_tick=now;
    int result=tracking_match_step(job,use_anchor);
    z72_u32 position=WORD(TRACK_WORK+0x44);
    if (result || BYTE(TRACK_TEMPLATE_INIT) || BYTE(TRACK_MATCH_STATUS) ||
        HALF(TRACK_WEAK_MATCHES) || !tracking_position_fits(position,extent,HALF(TRACK_WORK+0x3c))) {
        tracking_anchor.clean=0;
    } else if (tracking_anchor.clean) {
        tracking_anchor.position=position;
        tracking_anchor.tick=now;
        tracking_anchor.retry_tick=now-TRACK_RETRY_MS;
        tracking_anchor.valid=1;
    } else {
        tracking_anchor.clean=1;
    }
    return 0;
}

/* C 1.70 dispatches both stages on the native tracker worker. This module
 * owns the two slots and the last reliable position for that worker. */
static int ready(void)
{
    return WORD(TRACK_STEP_202)==TRACK_STEP_NATIVE && WORD(TRACK_STEP_205)==TRACK_STEP_NATIVE &&
           WORD(TRACK_STEP_NATIVE-1u)==0x4604b57cu && WORD(TRACK_MATCH_NATIVE-1u)==0x4fffe92du;
}

static void install(void)
{
    __atomic_store_n(&WORD(TRACK_STEP_202),(z72_u32)tracking_reacquire_step,__ATOMIC_RELEASE);
    __atomic_store_n(&WORD(TRACK_STEP_205),(z72_u32)tracking_reacquire_step,__ATOMIC_RELEASE);
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_tracking_reacquire={
    .prepare_hooks=ready,.install_hooks=install,.settings_profiles=reacquire_profiles,.setup=&reacquire_menu,
    .reset_custom=reacquire_reset_custom
};
