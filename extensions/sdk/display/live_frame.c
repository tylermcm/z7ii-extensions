/* SPDX-License-Identifier: MIT */
#include "live_frame.h"
#include "live_draw.h"
#include "diagnostics.h"
#include "display_state.h"
#include "features.h"

typedef z72_u32 u32;
enum { LCD_FIRST_FRAME_WAIT_MS=100 };

/* The native consumer has popped the source and still owns its descriptor
 * and planes at this call. Both display routes pass the descriptor in r5. */
static const struct z72_inline_site frame_site={
    .site=0x103e1deau,.original=0xfbc0f0f5u,.continuation=0xf20d983du,.island=0x100fff40u
};
static u32 installed;
static u32 preview_output,lcd_wait_started,lcd_handoff_count,lcd_wait_ms;

int z72_lcd_first_frame_pending(void)
{
    if (!z72_live_photo_ready() || __atomic_load_n(&preview_output,__ATOMIC_ACQUIRE)!=Z72_EVF_OUTPUT ||
        (Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=Z72_LCD_OUTPUT) return 0;
    u32 started=__atomic_load_n(&lcd_wait_started,__ATOMIC_RELAXED);
    u32 now=((u32 (*)(void))0x1062e59du)();
    if (!started && __atomic_compare_exchange_n(&lcd_wait_started,&started,now,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED))
        started=now;
    /* An unusual path may present from a native cached descriptor without
     * reaching this hook. Resume supplemental layers after a bounded wait. */
    return (int)(now-started)<LCD_FIRST_FRAME_WAIT_MS &&
        __atomic_load_n(&preview_output,__ATOMIC_ACQUIRE)==Z72_EVF_OUTPUT;
}

void z72_lcd_first_frame_collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"frame_hook",__atomic_load_n(&installed,__ATOMIC_ACQUIRE));
    z72_diagnostics_u32(log,"lcd_frame_handoffs",__atomic_load_n(&lcd_handoff_count,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"lcd_wait_to_submit_ms",__atomic_load_n(&lcd_wait_ms,__ATOMIC_RELAXED));
}

static int background_will_submit(u32 route,const void *packet)
{
    u32 phase=Z72_DISPLAY_BYTE(0xb1d178dcu),state=Z72_DISPLAY_WORD(0xb1808580u);
    /* The native layer-zero handler can return success after staging a
     * descriptor. Require its direct background-programming conditions. */
    return !*(const unsigned char *)packet && (phase==3 || phase==4) &&
        state>=0xb1800000u && state<=0xc0000000u-0x512u && !(state&3u) &&
        Z72_DISPLAY_BYTE(0xb180854cu)==(route==2) &&
        Z72_DISPLAY_WORD(state+0x240)==1 && Z72_DISPLAY_BYTE(state+0x511)==3;
}

static void background_submitted(u32 output)
{
    u32 previous=__atomic_load_n(&preview_output,__ATOMIC_RELAXED);
    if (previous==output) return;
    z72_live_draw_background(output,previous);
    __atomic_store_n(&preview_output,output,__ATOMIC_RELEASE);
    u32 started=__atomic_exchange_n(&lcd_wait_started,0,__ATOMIC_RELAXED);
    if (previous==Z72_EVF_OUTPUT && output==Z72_LCD_OUTPUT) {
        u32 elapsed=started ? ((u32 (*)(void))0x1062e59du)()-started : 0;
        __atomic_store_n(&lcd_wait_ms,elapsed,__ATOMIC_RELAXED);
        __atomic_fetch_add(&lcd_handoff_count,1,__ATOMIC_RELAXED);
    }
}

static void observe_frame(u32 route,u32 frame)
{
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->observe_display_frame) feature->observe_display_frame(route,frame);
    }
}

__attribute__((used,noinline))
static u32 frame_ready(u32 route,u32 *packet,u32 frame)
{
    u32 (*native)(u32,const void *)=(void *)0x104d756fu;
    if (route!=0 && route!=2) return native(route,packet);
    /* Keep the release observer order during startup and in movie mode.
     * Snapshot once so a mode change cannot double-dispatch this frame. */
    int photo=z72_live_photo_ready();
    if (!photo) {
        __atomic_store_n(&preview_output,0,__ATOMIC_RELEASE);
        __atomic_store_n(&lcd_wait_started,0,__ATOMIC_RELAXED);
        observe_frame(route,frame);
        return native(route,packet);
    }
    u32 output=route==0 ? Z72_LCD_OUTPUT : Z72_EVF_OUTPUT;
    int submitting= __atomic_load_n(&preview_output,__ATOMIC_RELAXED)!=output &&
        background_will_submit(route,packet);
    u32 result=native(route,packet);
    if (submitting && result==1) background_submitted(output);
    /* The caller returns the source to its owner after this hook returns. */
    observe_frame(route,frame);
    return result;
}

__attribute__((naked)) static u32 capture(u32 route,const void *packet)
{
    __asm__ volatile("mov r2,r5\n b frame_ready");
}

enum z72_inline_result z72_live_frame_install(void)
{
    if (__atomic_load_n(&installed,__ATOMIC_ACQUIRE)) return Z72_INLINE_READY;
    enum z72_inline_result result=z72_inline_call_install(&frame_site,(u32)capture);
    if (result==Z72_INLINE_READY) __atomic_store_n(&installed,1,__ATOMIC_RELEASE);
    return result;
}
