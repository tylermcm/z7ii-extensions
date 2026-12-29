/* SPDX-License-Identifier: MIT */
#include "focus_assist.h"
#include "focus_feedback.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
#define WORD(a) (*(const volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    PHASE_WORK=0xb21ade80u, PHASE_MEASUREMENT=PHASE_WORK+0xfb90u,
    PHASE_RESIDUAL=0xb1864560u, PHASE_INVALID=0x7fffffffu,
    CONTAF_OWNER=0xb1862dc4u, SHOOTING_MODE=0xb25519b8u,
    MEASURED_STATE=0xeaa8u, CONFIRMATION_MAX_AGE_MS=100
};

static u32 confirmed_session,confirmed_at;
static enum z72_inline_result feedback_hook;

static u32 now(void) { return CALL(0x1062e59du,u32,void)(); }

static int manual_owner(void)
{
    return WORD(CONTAF_OWNER)==PHASE_WORK && !WORD(PHASE_WORK+0xcu) &&
           !WORD(PHASE_WORK+0x38u) && WORD(SHOOTING_MODE)<=1u && !z72_photo_powering_off();
}

int mf_rangefinder_confirmed(u32 time)
{
    u32 token=mf_range_session(time);
    if (!token || __atomic_load_n(&confirmed_session,__ATOMIC_ACQUIRE)!=token) return 0;
    u32 stamp=__atomic_load_n(&confirmed_at,__ATOMIC_RELAXED);
    return time-stamp<=CONFIRMATION_MAX_AGE_MS &&
           __atomic_load_n(&confirmed_session,__ATOMIC_ACQUIRE)==token;
}

enum mf_range_state mf_rangefinder_state(u32 time)
{
    u32 session=mf_range_session(time);
    if (!session || !manual_owner()) return MF_RANGE_UNKNOWN;
    if (mf_rangefinder_confirmed(time)) return MF_RANGE_CONFIRMED;
    return mf_phase_direction(session,time)!=MF_DIRECTION_NONE ? MF_RANGE_DEFOCUSED : MF_RANGE_UNKNOWN;
}

static int confirmed_for_overlay(void) { return mf_rangefinder_confirmed(now()); }

static void observe_confirmation(u32 work,u32 confirmed)
{
    u32 token=0;
    if (confirmed && work==PHASE_WORK+0x129cu && manual_owner() && WORD(work+MEASURED_STATE)==1) {
        u32 time=now();
        token=mf_range_session(time);
        if (token) __atomic_store_n(&confirmed_at,time,__ATOMIC_RELAXED);
    }
    __atomic_store_n(&confirmed_session,token,__ATOMIC_RELEASE);
}

static u32 phase_decision(const u32 *input,u32 *output)
{
    u32 (*native)(const u32 *,u32 *)=(void *)0x102b0389u;
    if (!mf_session() || !mf_rangefinder_enabled() || input[0]!=PHASE_WORK ||
        input[1]!=PHASE_MEASUREMENT || input[2] || input[3]!=1 || !manual_owner())
        return native(input,output);

    int residual=(int)WORD(PHASE_RESIDUAL);
    if (residual<-MF_RANGE_TOLERANCE || residual>MF_RANGE_TOLERANCE ||
        WORD(PHASE_MEASUREMENT+4u)==PHASE_INVALID || !mf_range_session(now()))
        return native(input,output);

    u32 configuration=WORD(PHASE_WORK+0x124cu);
    if (!configuration || WORD(configuration+0x218u)!=16) return native(input,output);

    /* Both native checks consume the tolerance from the same frame input. */
    u32 adjusted[12];
    for (u32 i=0;i<12u;++i) adjusted[i]=input[i];
    adjusted[2]=MF_RANGE_TOLERANCE;
    return native(adjusted,output);
}

enum z72_inline_result mf_rangefinder_install(void)
{
    static const struct z72_focus_feedback feedback={observe_confirmation,confirmed_for_overlay};
    static const struct z72_inline_site site={0x102605d8u,0xfed6f04fu,0xd1232800u,0x100ffd68u};
    if (feedback_hook==Z72_INLINE_BUSY)
        feedback_hook=z72_focus_feedback_install(Z72_FOCUS_FEEDBACK_MF,&feedback);
    if (feedback_hook!=Z72_INLINE_READY) return feedback_hook;
    return z72_inline_call_install(&site,(u32)phase_decision);
}
