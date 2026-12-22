/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "display_state.h"
#include "histogram.h"
#include "lcd_presets.h"
#ifdef Z72_TOP_DISPLAY_TEST
#include "../top_display_histogram/tdh.h"
#endif

typedef z72_u32 u32;
typedef unsigned char u8;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))
#define CALL(a, result, ...) ((result (*)(__VA_ARGS__))(a))

#define DISPLAY_SNAPSHOT 0xb202be70u
#define LAST_DISPLAY_SNAPSHOT 0xb202c1f4u
#define DISPLAY_UPDATE_TICK 0xb181dd90u
#define HISTOGRAM_MASKS 0xb181f8b0u
#define HISTOGRAM_WIDGET 32u
#define DEFAULT_DRAW 0x106eefb3u
#define HISTOGRAM_DRAW 0x10521c39u
#define EXTRA_UPDATE_INTERVAL 100u
#define SHOOTING_MODE 0xb25519b8u

/* The two callbacks run on the same GUI task. A nested stock display pass
 * must not overwrite the outer pass's timing or start another submission. */
static u32 gui_depth,tick_before,output_before;
static u32 last_extra_update_end;
static u32 stock_lcd_hidden,paint_orientation;
static _Alignas(64) u32 histogram_samples[256];
static volatile u32 paint_visible;

static u32 histogram_painter(u32 object,u32 next,u32 c,u32 d)
{
    u32 visible=WORD(object+0x28);
    if (visible) {
        if (paint_orientation) {
            paint_visible=histogram_draw_rotated(paint_orientation);
            return 1;
        }
        paint_visible=1;
    }
    return CALL(HISTOGRAM_DRAW,u32,u32,u32,u32,u32)(object,next,c,d);
}

static u32 native_sampling_allowed(void)
{
    u32 (*property)(u32)=CALL(0x1063c7d5,u32,u32);
    if (property(0x168c)==1) return 1;
    return property(0x112c)==1 && !CALL(0x105b0505,u32,void)() &&
           !CALL(0x1062031d,u32,void)();
}

static void layout_histogram(void)
{
    CALL(0x1055503b,void,u32)(HISTOGRAM_WIDGET);
    CALL(0x10555007,void,u32)(HISTOGRAM_WIDGET);
    CALL(0x10522ec9,void,u32)(HISTOGRAM_WIDGET);
}

static u32 histogram_masks_match(void)
{
    for (u32 i=0;i<9;++i)
        if (WORD(HISTOGRAM_MASKS+4*i)!=0x444u) return 0;
    return 1;
}

static void set_histogram_masks(u32 mask)
{
    for (u32 i=0;i<9;++i) WORD(HISTOGRAM_MASKS+4*i)=mask;
}

/* Freestanding module builds do not link the compiler's division helper. */
static u32 average(u32 total,u32 count)
{
    u32 quotient=0,remainder=0;
    for (int bit=31;bit>=0;--bit) {
        remainder=(remainder<<1)|((total>>bit)&1);
        if (remainder>=count) {
            remainder-=count;
            quotient|=1u<<bit;
        }
    }
    return quotient;
}

static void update_histogram(u32 page,int custom)
{
    if (BYTE(DISPLAY_SNAPSHOT+0x19e)!=page) return;
    if (BYTE(LAST_DISPLAY_SNAPSHOT+0x19e)!=page) return;
    if (BYTE(DISPLAY_SNAPSHOT+0x1a6) || BYTE(0xb1821b18) || BYTE(0xb202e294))
        return;
    if (CALL(0x104a9825,u32,void)()) return;
    if (!CALL(0x1052336b,u32,void)()) return;
    if (CALL(0x10630d23,u32,void)()==1) return;
    if (CALL(0x1061dd6d,u32,u32)(12)) return;
    u32 output=z72_active_photo_output();
    if (!output) return;
    if (z72_display_work_pending()) return;

    u32 object=WORD(HISTOGRAM_CONTROL+0x24);
    if (object<0xb1800000u || object>=0xc0000000u || (object&3)) return;
    if (BYTE(HISTOGRAM_CONTROL) || BYTE(HISTOGRAM_CONTROL+1)) return;
    if (!native_sampling_allowed()) return;
    if (!histogram_masks_match()) return;

    _Alignas(4) u8 readiness[0x468];
    CALL(0x106b8dcf,void,void *)(readiness);
    if (readiness[0x28] || readiness[0x29]) return;
    if (!CALL(0x1063d397,u32,u32 *)(histogram_samples)) return;
#ifdef Z72_TOP_DISPLAY_TEST
    tdh_offer_samples(histogram_samples);
#endif

    u32 peak=0,total=0,count=0;
    for (u32 i=0;i<256;++i) {
        u32 bin=histogram_samples[i];
        if (bin>peak) peak=bin;
        if (bin) { total+=bin; ++count; }
    }
    if (!count) return;
    if (z72_active_photo_output()!=output || z72_display_work_pending()) return;
    u32 scale=average(total,count)<<2;
    if (peak<scale) scale=peak;
    for (u32 i=0;i<256;++i) WORD(HISTOGRAM_BINS+4*i)=histogram_samples[i];
    WORD(HISTOGRAM_STATE+0x34)=scale;
    BYTE(HISTOGRAM_STATE+0x10)=1;

    /* This runs on the GUI task after the stock display pass. The masks only
     * need to be extended during placement of this one widget. */
    BYTE(HISTOGRAM_CONTROL)=1;
    BYTE(HISTOGRAM_CONTROL+1)=1;
    if (custom) {
        for (u32 bank=0;bank<3;++bank) WORD(HISTOGRAM_MASKS+12*bank)=0x444u|(0x111u<<page);
    } else set_histogram_masks(0xcccu);
    layout_histogram();
    if (custom) {
        for (u32 bank=0;bank<3;++bank) WORD(HISTOGRAM_MASKS+12*bank)=0x444u;
    } else set_histogram_masks(0x444u);
    if (WORD(HISTOGRAM_CONTROL+0x24)!=object) return;
    const u32 painter=WORD(object+0x4c);
    if (BYTE(HISTOGRAM_CONTROL+1)==1 && (painter==DEFAULT_DRAW || painter==HISTOGRAM_DRAW)) {
        CALL(0x10526171,void,void)();
        if (WORD(HISTOGRAM_CONTROL+0x24)!=object) return;
        if (WORD(object+0x4c)==HISTOGRAM_DRAW) {
            paint_visible=0;
            paint_orientation=histogram_lcd_orientation();
            CALL(0x10739a7d,u32,u32,u32)(object,(u32)histogram_painter);
            u32 drawn=CALL(0x1052273f,u32,void)();
            paint_orientation=0;
            /* The native submit consumes dirty callbacks synchronously.
             * Restore the ordinary painter before another page can use it. */
            if (WORD(HISTOGRAM_CONTROL+0x24)!=object) return;
            CALL(0x10739a7d,u32,u32,u32)(object,DEFAULT_DRAW);
            if (drawn && paint_visible && BYTE(DISPLAY_SNAPSHOT+0x19e)==page &&
                z72_active_photo_output()==output && !CALL(0x106355a1,u32,void)()) {
                /* The stock present routine routes the current output. */
                CALL(0x105218bb,void,void)();
                return;
            }
            CALL(0x1063618b,u32,u32,u32)(object,1);
        }
    }

    BYTE(HISTOGRAM_STATE+0x10)=0;
    BYTE(HISTOGRAM_CONTROL)=1;
    BYTE(HISTOGRAM_CONTROL+1)=0;
    layout_histogram();
}

static int live_view_page(void)
{
    const u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    const u32 operation=BYTE(DISPLAY_SNAPSHOT);
    return (operation==0 || operation==2 || operation==5) &&
        !BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu &&
        !BYTE(DISPLAY_SNAPSHOT+0x1a6u) && !WORD(0xb181dabcu) &&
        !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
}

enum waveform_view histogram_waveform_view(void)
{
    if (histogram_mode()!=EXPOSURE_WAVEFORM || !live_view_page()) return WAVEFORM_HIDDEN;
    u32 page=BYTE(DISPLAY_SNAPSHOT+0x19e);
    u32 mode=WORD(SHOOTING_MODE);
    /* Video standby and recording share the stock DISP histogram page. */
    if (mode) return mode==1 && page==2 ? WAVEFORM_MOVIE : WAVEFORM_HIDDEN;
    int overlays=z72_lcd_preset_overlays();
    int visible=overlays==Z72_LCD_NATIVE ? page==2 || page==3 :
                (overlays&Z72_LCD_HISTOGRAM) && (page==0 || page==3);
    return visible ? WAVEFORM_PHOTO : WAVEFORM_HIDDEN;
}

static void before_live(void)
{
    if (++gui_depth!=1) return;
    tick_before=WORD(DISPLAY_UPDATE_TICK);
    output_before=WORD(Z72_ACTIVE_OUTPUT_BITS);
    int live=!WORD(SHOOTING_MODE) && live_view_page();
    u32 orientation=live ? histogram_lcd_orientation() : 0;
    u32 page=BYTE(DISPLAY_SNAPSHOT+0x19e);
    int overlays=z72_lcd_preset_overlays();
    int visible=overlays==Z72_LCD_NATIVE ? page==2 || page==3 : (overlays&Z72_LCD_HISTOGRAM)!=0;
    histogram_clear_rotated(visible ? orientation : 0,live);
    if (orientation && (page==2 || BYTE(LAST_DISPLAY_SNAPSHOT+0x19e)==2) &&
        histogram_masks_match() && !z72_display_work_pending()) {
        /* The stock pass still samples page 2. Suppress only its LCD widget
         * for this pass, and leave the native EVF banks alone. */
        for (u32 bank=0;bank<3;++bank) WORD(HISTOGRAM_MASKS+12*bank)=0;
        stock_lcd_hidden=1;
    }
}

static void update_if_due(void)
{
    if (WORD(SHOOTING_MODE) || !live_view_page()) return;
    const u32 page=BYTE(DISPLAY_SNAPSHOT+0x19e);
    int overlays=z72_lcd_preset_overlays();
    u32 orientation=histogram_lcd_orientation();
    int rotated_stock=stock_lcd_hidden && orientation && page==2 && overlays==Z72_LCD_NATIVE;
    if (!rotated_stock &&
        (overlays==Z72_LCD_NATIVE ? page!=3 : (!(overlays&Z72_LCD_HISTOGRAM) || (page!=0 && page!=3)))) return;
    const u32 after=WORD(DISPLAY_UPDATE_TICK);
    if ((!after || after==tick_before) && CALL(0x1061e41d,u32,void)()) return;
    const u32 now=CALL(0x1062e59d,u32,void)();
    if (output_before!=WORD(Z72_ACTIVE_OUTPUT_BITS)) {
        last_extra_update_end=now;
        return;
    }
    if (!now || (last_extra_update_end && now-last_extra_update_end<EXTRA_UPDATE_INTERVAL)) return;
    if (rotated_stock) {
        if (!BYTE(HISTOGRAM_CONTROL+1) && !z72_display_work_pending() &&
            histogram_draw_rotated(orientation) && histogram_lcd_orientation()==orientation &&
            !CALL(0x106355a1u,u32,void)()) CALL(0x105218bbu,void,void)();
    } else update_histogram(page,overlays!=Z72_LCD_NATIVE);
    /* Measure from completion, including the render wait. */
    last_extra_update_end=CALL(0x1062e59d,u32,void)();
}

static void after_live(void)
{
    if (gui_depth==1) {
        if (stock_lcd_hidden)
            for (u32 bank=0;bank<3;++bank) WORD(HISTOGRAM_MASKS+12*bank)=0x444u;
        update_if_due();
        stock_lcd_hidden=0;
    }
    --gui_depth;
}

static int ready(void)
{
    return WORD(0xb202f728u)==0xb1821b1cu &&
           WORD(0x1094aaa4u)==0xb181f8acu && WORD(0xb181f8d8u)==HISTOGRAM_CONTROL;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_histogram_horizon={
    .setup=&histogram_menu,.load_settings=histogram_load_settings,.reset_custom=histogram_reset_custom,
    .prepare_hooks=ready,.update_live=before_live,.after_live=after_live,
    .observe_display_frame=waveform_observe_frame,
};
