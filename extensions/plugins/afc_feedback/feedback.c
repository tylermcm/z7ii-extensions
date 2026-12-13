/* SPDX-License-Identifier: MIT */
#include "feedback.h"
#include "extension_settings.h"
#include "inline_call.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    AF_C=2, AF_DRIVE=0xb23f7edcu, AF_DRIVE_MODE=AF_DRIVE+0x25,
    MOVIE_MODE=0xb25519b8u, CONTAF_OWNER=0xb1862dc4u,
    MEASURED_STATE=0xeaa8, AF_OVERLAY_MODE=0xb181a545u,
    BEEP_MODE=0x1263, BEEP_OFF=2, SILENT_PHOTOGRAPHY=0x057a,
    FRAME_ACTIVE=1, FRAME_FOCUSED=2, FOCUS_MAX_AGE_MS=150
};

static const struct z72_inline_site confirmation_site={
    .site=0x1022245eu,.original=0xfe55f7fdu,.continuation=0x6ba060b0u,.island=0x100fff20u
};
static const struct z72_inline_site overlay_site={
    .site=0x1057ff0eu,.original=0xfc16f7ffu,.continuation=0xf1386e60u,.island=0x100fff28u
};
/* The stock focus report checks the beep switch before latching the tone.
 * Timer, touch and menu preview calls use other paths to the sound service. */
static const struct z72_inline_site single_af_beep_site={
    .site=0x1022ba4cu,.original=0xfab7f124u,.continuation=0xd00b2802u,.island=0x100ffec8u
};
static enum z72_inline_result overlay_hook,confirmation_hook,single_af_beep_hook;
static u32 confirmed_at,last_confirmed;
static u32 saved_mode,beep_mode=FOCUS_BEEP_BOTH;
static int beep_menu_published;

static int valid_mode(u32 mode) { return mode<FOCUS_BEEP_COUNT; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFBEEP",0x31504641u,valid_mode);

static void load_mode(void)
{
    int saved=extension_settings_select(&config);
    saved_mode=saved<0 ? FOCUS_BEEP_BOTH : (u32)saved;
}

u32 focus_beep_mode(void) { return __atomic_load_n(&beep_mode,__ATOMIC_ACQUIRE); }

int focus_beep_save(u32 mode)
{
    if (mode==focus_beep_mode()) return 1;
    if (!extension_settings_save(&config,mode)) return 0;
    __atomic_store_n(&beep_mode,mode,__ATOMIC_RELEASE);
    return 1;
}

static u32 single_af_beep_mode(u32 property)
{
    if (focus_beep_mode()==FOCUS_BEEP_AF_C) return BEEP_OFF;
    return CALL(0x1034ffbfu,u32,u32)(property);
}

static int afc_active(void)
{
    return WORD(AF_DRIVE) && BYTE(AF_DRIVE_MODE)==AF_C && !WORD(MOVIE_MODE);
}

/* Keep zero available for the invalid timestamp, including across tick wrap. */
static u32 focus_tick(void) { return CALL(0x1062e59du,u32,void)()|1u; }

static int recently_confirmed(void)
{
    u32 stamp=__atomic_load_n(&confirmed_at,__ATOMIC_ACQUIRE);
    return stamp && focus_tick()-stamp<=FOCUS_MAX_AGE_MS;
}

static void play_focus_beep(void *unused)
{
    (void)unused;
    if (focus_beep_mode()!=FOCUS_BEEP_AF_S && afc_active() && recently_confirmed() &&
        CALL(0x1034ffbfu,u32,u32)(BEEP_MODE)!=BEEP_OFF &&
        CALL(0x1063c7d5u,u32,u32)(SILENT_PHOTOGRAPHY)!=1)
        CALL(0x1037482du,u32,u32,void (*)(u32,const void *))(0,0);
}

static u32 confirm_focus(u32 work)
{
    /* CONTAF computes the independent confirmation here; states 1 and 3
     * produce result 2 in the later 0x10220028 focus report. */
    u32 confirmed=CALL(0x1022010du,u32,u32)(work);
    u32 owner=WORD(CONTAF_OWNER);
    if (!afc_active() || !owner || WORD(owner+0xc)!=AF_C) {
        last_confirmed=0;
        __atomic_store_n(&confirmed_at,0,__ATOMIC_RELEASE);
        return confirmed;
    }
    u32 state=WORD(work+MEASURED_STATE);
    if (!confirmed || (state!=1 && state!=3)) {
        __atomic_store_n(&confirmed_at,0,__ATOMIC_RELEASE);
        return confirmed;
    }

    u32 now=focus_tick();
    int acquired=!last_confirmed || now-last_confirmed>FOCUS_MAX_AGE_MS;
    last_confirmed=now;
    __atomic_store_n(&confirmed_at,now,__ATOMIC_RELEASE);
    if (acquired && focus_beep_mode()!=FOCUS_BEEP_AF_S)
        CALL(0x10228d3bu,void,void (*)(void *),const void *,u32)(play_focus_beep,0,0);
    return confirmed;
}

static u32 focus_overlay(unsigned char *frame)
{
    u32 result=CALL(0x1057f73fu,u32,unsigned char *)(frame);
    if (BYTE(AF_OVERLAY_MODE)!=AF_C || !afc_active() || !recently_confirmed()) return result;

    /* Reuse the AF-S palette selector for the visible focus point or eye box.
     * Geometry, visibility and the native painter stay in the display task. */
    if (frame[0xb] && frame[0xa]<=FRAME_ACTIVE) frame[0xa]=FRAME_FOCUSED;
    if ((frame[4]==5 || frame[4]==6) && frame[0xd] && frame[0xc]<=FRAME_ACTIVE)
        frame[0xc]=FRAME_FOCUSED;
    return result;
}

static void install_feedback(void)
{
    if (overlay_hook==Z72_INLINE_BUSY)
        overlay_hook=z72_inline_call_install(&overlay_site,(u32)focus_overlay);
    if (overlay_hook==Z72_INLINE_READY && confirmation_hook==Z72_INLINE_BUSY)
        confirmation_hook=z72_inline_call_install(&confirmation_site,(u32)confirm_focus);
    if (confirmation_hook!=Z72_INLINE_READY || beep_menu_published) return;
    if (single_af_beep_hook==Z72_INLINE_BUSY)
        single_af_beep_hook=z72_inline_call_install(&single_af_beep_site,(u32)single_af_beep_mode);
    if (single_af_beep_hook==Z72_INLINE_READY && focus_beep_menu_publish()) {
        __atomic_store_n(&beep_mode,saved_mode,__ATOMIC_RELEASE);
        beep_menu_published=1;
    }
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_afc_feedback={
    .resources=&focus_beep_resources,.prepare_hooks=focus_beep_menu_prepare,
    .load_settings=load_mode,.update_live=install_feedback,
};
