/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "lcd_presets.h"
#include "display_state.h"
#include "photo_status.h"
enum { Z72_DISP_SHUTTER=1, Z72_DISP_APERTURE=2, Z72_DISP_ISO=4, Z72_DISP_SHOOTING=8,
       Z72_DISP_RELEASE=16, Z72_DISP_FOCUS=32, Z72_DISP_STATUS=64, Z72_DISP_FOCAL=128 };
#define DISP_WORD(a) (*(volatile z72_u32 *)(a))
#define DISP_BYTE(a) (*(volatile unsigned char *)(a))
#define DISP_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define DISP_INFORMATION_APP 0xb1823598u
#define DISP_INFORMATION_KEY 0x104ea4cfu
#define DISP_INFORMATION_UPDATE 0x104ea8e9u
#define DISP_WIDGETS 64u
#define DISP_COUNT_WIDGET 16u
#define DISP_COUNT_CONTROLS 0xb2bb1f88u
#define DISP_COUNT_PAINTER 0x10650bd1u
#define DISP_PHOTO_LCD_PROPERTY 0x3b15u

static z72_u32 disp_preset_index,disp_active,disp_saved_page,disp_owned_page;
static z72_u32 disp_masks[DISP_WIDGETS],disp_operation_masks[DISP_WIDGETS],disp_mask_key=0xffffffffu;
static volatile z72_u32 disp_dirty;
static z72_u32 disp_restore_pending;
static int disp_stored_preset;
static z72_u32 disp_changed_ms,disp_save_attempts;

static void disp_load_settings(void)
{
    disp_stored_preset=disp_load();
    disp_preset_index=disp_stored_preset<0 ? 0u : (z72_u32)disp_stored_preset;
}

static void disp_select_page(z72_u32 page)
{
    __atomic_store_n(&disp_preset_index,page,__ATOMIC_RELEASE);
    /* Coalesce rapid presses. Only a GUI refresh may commit the selection. */
    disp_changed_ms=DISP_CALL(0x1062e59du,z72_u32,void)();
    disp_save_attempts=(int)page==disp_stored_preset ? 0u : 2u;
}

static int disp_photo_mode(void)
{
    /* The OSD setter selects its bank using property 0x168c, which can
     * change independently of the shooting-mode word during handoff. */
    return !DISP_WORD(0xb25519b8u) &&
        !DISP_CALL(0x1063c7d5u,z72_u32,z72_u32)(0x168cu);
}

/* Photo LCD only. The stock parameter display has its own app and snapshot;
 * menus, playback, movie mode and other outputs retain their native policy. */
static z72_u32 disp_photo_context(void)
{
    z72_u32 menu=DISP_BYTE(0xb1824f0cu),playback=DISP_BYTE(0xb1828174u);
    return (DISP_WORD(0xb181d3a4u)&7u)==1 && !DISP_BYTE(0xb181da91u) &&
        !DISP_WORD(0xb25519b8u) &&
        !DISP_WORD(0xb181dabcu) && !(menu>=1 && menu<=3) &&
        !(playback>=1 && playback<=3);
}

static z72_u32 disp_live_overlay_ok(void)
{
    z72_u32 op=DISP_BYTE(0xb202be70u);
    return op==0 || op==2 || op==5;
}

static z72_u32 disp_photo_lcd(void)
{
    return disp_photo_context() && !DISP_BYTE(0xb1821b18u) &&
        DISP_WORD(0xb202f728u)==0xb1821b1cu && disp_live_overlay_ok() &&
        !DISP_BYTE(0xb202c016u) && !DISP_BYTE(0xb202c017u);
}

static z72_u32 disp_information_visible(void)
{
    return disp_photo_context() && DISP_BYTE(0xb1821b18u)==15 &&
        DISP_WORD(0xb202f764u)==DISP_INFORMATION_APP;
}

/* No master switch: the module owns the DISP cycle only while some Display
 * differs from the camera's own screens. */
static z72_u32 disp_custom_cycle(void) { return disp_customized(); }

static int disp_overlays(void)
{
    if (!__atomic_load_n(&disp_active,__ATOMIC_ACQUIRE) || !disp_custom_cycle()) return Z72_LCD_NATIVE;
    if (disp_information_visible()) return 0;
    z72_u32 page=__atomic_load_n(&disp_preset_index,__ATOMIC_ACQUIRE);
    if (!disp_photo_lcd() || page>=DISP_LIVE_PAGES || disp_stock(page)) return Z72_LCD_NATIVE;
    z72_u32 layout=disp_components(page);
    return (int)(layout&DISP_GRID_MASK) |
           (layout&DISP_HISTOGRAM ? Z72_LCD_HISTOGRAM : 0) |
           (layout&DISP_HIGHLIGHTS ? Z72_LCD_HIGHLIGHTS : 0);
}

static void disp_count_bracket_paint(z72_u32 object,z72_u32 check_pending)
{
    if (disp_overlays()!=Z72_LCD_NATIVE && disp_photo_lcd() &&
        disp_preset_index<DISP_LIVE_PAGES && !(disp_components(disp_preset_index)&Z72_DISP_STATUS))
        DISP_CALL(0x106361b7u,void,z72_u32,z72_u32)(object,0);
    DISP_CALL(DISP_COUNT_PAINTER,void,z72_u32,z72_u32)(object,check_pending);
}

static void disp_count_brackets(int hide)
{
    /* The native count callback still enables subcontrols 1-4 when the
     * count is masked out. Hide them in the native dirty-list pass so the
     * original painter clears their previous pixels. */
    z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*DISP_COUNT_WIDGET);
    if (DISP_WORD(descriptor+0x2c)!=DISP_COUNT_CONTROLS) return;
    z72_u32 expected=hide ? DISP_COUNT_PAINTER : (z72_u32)disp_count_bracket_paint;
    z72_u32 replacement=hide ? (z72_u32)disp_count_bracket_paint : DISP_COUNT_PAINTER;
    for (z72_u32 i=1;i<=4;++i) {
        z72_u32 object=DISP_WORD(DISP_COUNT_CONTROLS+48*i+0x24);
        if (object<0xb1800000u || object>0xc0000000u-0x50u || (object&3u) ||
            DISP_WORD(object+0x4c)!=expected) continue;
        DISP_WORD(object+0x4c)=replacement;
        /* A rebuilt object may already have painted before it was bound. */
        if (hide) DISP_CALL(0x106361b7u,void,z72_u32,z72_u32)(object,0);
    }
}

void disp_settings_changed(void)
{
    __atomic_store_n(&disp_dirty,1,__ATOMIC_RELEASE);
}

static z72_u32 disp_next(z72_u32 start)
{
    for (z72_u32 i=1;i<=DISP_CHOICES;++i) {
        z72_u32 page=start+i;
        if (page>=DISP_CHOICES) page-=DISP_CHOICES;
        z72_u32 bit=page==DISP_LIVE_PAGES ? DISP_INFO_PAGE : 1u<<page;
        if (disp_settings()&bit) return page;
    }
    return 0; /* Configuration validation keeps at least one page enabled. */
}

static const unsigned char information_groups[DISP_WIDGETS]={
    [10]=Z72_DISP_SHUTTER,[11]=Z72_DISP_APERTURE,[15]=Z72_DISP_ISO,
    [5]=Z72_DISP_SHOOTING,[3]=Z72_DISP_RELEASE,[6]=Z72_DISP_FOCUS,
    [2]=Z72_DISP_STATUS,[7]=Z72_DISP_STATUS,[8]=Z72_DISP_STATUS,[9]=Z72_DISP_STATUS,
    [13]=Z72_DISP_STATUS,[14]=Z72_DISP_STATUS,[DISP_COUNT_WIDGET]=Z72_DISP_STATUS,[17]=Z72_DISP_STATUS,
    [26]=Z72_DISP_STATUS,[27]=Z72_DISP_STATUS,[34]=Z72_DISP_STATUS,[38]=Z72_DISP_STATUS,
    [40]=Z72_DISP_STATUS, /* Native shutter type, separate from shutter speed. */
    [41]=Z72_DISP_STATUS,[44]=Z72_DISP_STATUS,[46]=Z72_DISP_STATUS,
    [48]=Z72_DISP_STATUS, /* Silent photography replaces the native shutter type icon. */
    [50]=Z72_DISP_STATUS,
    [52]=Z72_DISP_STATUS, /* Native VR indicator beside focal length. */
    [53]=Z72_DISP_STATUS,[60]=Z72_DISP_FOCAL};

static void disp_restore_page(void)
{
    if (!disp_restore_pending) return;
    z72_u32 page=DISP_CALL(0x1063c7d5u,z72_u32,z72_u32)(DISP_PHOTO_LCD_PROPERTY);
    if (page!=disp_owned_page || page==disp_saved_page ||
        DISP_CALL(0x1063c7e1u,z72_u32,z72_u32,z72_u32)(DISP_PHOTO_LCD_PROPERTY,disp_saved_page))
        disp_restore_pending=0;
}

static void disp_restore(int photo_mode)
{
    if (!disp_active) return;
    __atomic_store_n(&disp_active,0,__ATOMIC_RELEASE);
    for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
        if (!information_groups[i]) continue;
        z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*i);
        DISP_WORD(descriptor+4)=(DISP_WORD(descriptor+4)&~0x99u)|disp_masks[i];
        DISP_WORD(descriptor+0x10)=(DISP_WORD(descriptor+0x10)&~0x99u)|disp_operation_masks[i];
    }
    __asm__ volatile("dmb sy" ::: "memory");
    disp_count_brackets(0);
    disp_restore_pending=1;
    disp_mask_key=0xffffffffu;
    if (photo_mode) {
        disp_restore_page();
        DISP_CALL(0x10554cf9u,void,void)();
    }
}

/* Run on the existing GUI task before the native snapshot and layout pass.
 * Use native standard/horizon pages so angle sampling and page cleanup remain
 * native. Never disguise the snapshot by changing it around a callback. */
static void disp_update(void)
{
    const int photo_mode=disp_photo_mode();
    if (photo_mode) {
        disp_restore_page();
        if (disp_restore_pending) return;
    }
    if (!photo_mode || (!disp_photo_lcd() && !disp_information_visible()) ||
        !disp_custom_cycle() ||
        DISP_CALL(0x1055213bu,z72_u32,void)()!=DISP_PHOTO_LCD_PROPERTY) {
        disp_restore(photo_mode);
        return;
    }
    if (DISP_CALL(0x106355a1u,z72_u32,void)()) return;
    z72_u32 page=DISP_CALL(0x1063c7d5u,z72_u32,z72_u32)(DISP_PHOTO_LCD_PROPERTY);
    if (page>4) {
        disp_restore(1);
        return;
    }
    if (!disp_active) {
        if (DISP_BYTE(0xb202be70u)) return;
        for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
            if (!information_groups[i]) continue;
            z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*i);
            disp_masks[i]=DISP_WORD(descriptor+4)&0x99u;
            disp_operation_masks[i]=DISP_WORD(descriptor+0x10)&0x99u;
        }
        disp_saved_page=page; disp_owned_page=page;
        __atomic_store_n(&disp_active,1,__ATOMIC_RELEASE);
    } else if (page!=disp_owned_page) {
        /* Live view can reopen on a stock page. Save it for the next exit
         * and reapply the still-selected custom preset in this GUI pass. */
        disp_saved_page=page;
        disp_owned_page=page;
        disp_mask_key=0xffffffffu;
    }
    z72_u32 bit=disp_preset_index==DISP_LIVE_PAGES ? DISP_INFO_PAGE : 1u<<disp_preset_index;
    if (!(disp_settings()&bit))
        disp_select_page(disp_next(disp_preset_index));
    z72_u32 information=disp_preset_index==DISP_LIVE_PAGES;
    /* A Display at its default is Nikon's own screen N with native masks. */
    z72_u32 stock=disp_stock(disp_preset_index);
    z72_u32 layout=information ? 0 : disp_components(disp_preset_index);
    z72_u32 base=information ? 4u : stock ? disp_preset_index : (layout&DISP_HORIZON) ? 3u : 0u;
    z72_u32 details=stock ? DISP_DETAILS : layout&DISP_DETAILS;
    /* Show the native ISO adjustment text while the ISO button is held. */
    if (!information && DISP_BYTE(0xb202be70u)==5) details|=Z72_DISP_ISO;
    z72_u32 key=(stock<<16)|(disp_preset_index<<8)|details;
    z72_u32 dirty=__atomic_exchange_n(&disp_dirty,0,__ATOMIC_ACQ_REL);
    if (key!=disp_mask_key || dirty) {
        /* Explicit ordinary status groups only. Unidentified controls,
         * always-visible warnings and the separate AF layer stay native. */
        for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
            if (!information_groups[i]) continue; /* Other controls have their own owners. */
            z72_u32 ordinary=information_groups[i];
            /* Snapshot +0x300 selects the second LCD bank during the observed
             * AF operation. Leave the other outputs and third bank native. */
            for (z72_u32 bank=0;bank<2;++bank) {
                z72_u32 mask=bank ? disp_operation_masks[i] : disp_masks[i];
                if (!information && !stock) {
                    z72_u32 visible=details&ordinary;
                    /* Cover page 0/3 in both native visibility nibbles. */
                    mask=(visible && (mask&1u)) ? 0x99u : 0u;
                }
                z72_u32 addr=DISP_WORD(0x1094aa24u+4*i)+(bank ? 0x10u : 4u);
                DISP_WORD(addr)=(DISP_WORD(addr)&~0x99u)|mask;
            }
        }
        __asm__ volatile("dmb sy" ::: "memory");
        disp_mask_key=key;
        DISP_CALL(0x10554cf9u,void,void)();
        z72_photo_status_invalidate();
    }
    if (page!=base) {
        if (!DISP_CALL(0x105543bbu,z72_u32,z72_u32)(base)) {
            /* The native OSD setter writes its snapshot before the property.
             * Roll back through the same API if the property write fails. */
            DISP_CALL(0x105543bbu,z72_u32,z72_u32)(disp_owned_page);
            disp_restore(1);
            return;
        }
        disp_owned_page=base;
        DISP_CALL(0x10554cf9u,void,void)();
        z72_photo_status_invalidate();
    }
    disp_count_brackets(!information && !(details&Z72_DISP_STATUS) && disp_photo_lcd());
    /* Page four is a native app transition, not just an OSD property. Retry on
     * the next idle update if the stock controller is temporarily blocked. */
    if (information && disp_photo_lcd() && !DISP_BYTE(0xb202be70u))
        DISP_CALL(0x1061ff63u,void,z72_u32)(0xb1821b1cu);
    else if (!information && disp_information_visible())
        DISP_CALL(0x105af219u,void,z72_u32,z72_u32,z72_u32)(DISP_INFORMATION_APP,4,0x100000);
}

static z72_u32 disp_can_change(void)
{
    /* Input ownership must not depend on the renderer being idle, or on an
     * earlier GUI pass having installed our layout. Consume the eligible DISP
     * request now; disp_update applies it when rendering can proceed. */
    if (DISP_BYTE(0xb202be70u) || (!disp_photo_lcd() && !disp_information_visible()) ||
        !disp_custom_cycle() || !disp_photo_mode()) return 0;
    /* Match the actual OSD/DISP handler (0x105543d3), rather than the zoom
     * handler's operation flags. Rendering-busy checks belong to disp_update. */
    if (disp_information_visible()) {
        z72_u32 state=DISP_BYTE(0xb2030091u)&63u;
        if (state==2 || state==5) return 0;
    } else {
        if (DISP_CALL(0x10630d23u,z72_u32,void)()==1) return 0;
        z72_u32 monitor=DISP_CALL(0x10631501u,z72_u32,void)();
        if ((monitor==3 || monitor==4) &&
            (!DISP_CALL(0x1069577du,z72_u32,void)() || DISP_CALL(0x1063192du,z72_u32,void)())) return 0;
    }
    if (!DISP_CALL(0x1061dd6du,z72_u32,z72_u32)(0x2a) &&
        (DISP_CALL(0x1061dd6du,z72_u32,z72_u32)(2) ||
         !DISP_CALL(0x10631f23u,z72_u32,void)())) return 0;
    return !DISP_CALL(0x10633d5du,z72_u32,void)() &&
           !DISP_CALL(0x10633d45u,z72_u32,void)();
}

static void disp_advance(void)
{
    z72_u32 next=disp_next(disp_preset_index);
    if (next==disp_preset_index) return;
    disp_select_page(next);
    disp_settings_changed();
    disp_update();
}

static int disp_key(z72_u32 key,z72_u32 *result)
{
    if (key!=0x28 || (!disp_photo_lcd() && !disp_information_visible()) ||
        !disp_photo_mode()) return 0;
    disp_update();
    if (!disp_can_change()) return 0;
    disp_advance();
    *result=0x101;
    return 1;
}

static z72_u32 disp_information_key(z72_u32 key,z72_u32 a,z72_u32 b,z72_u32 c)
{
    if (key==0x28 && disp_can_change()) {
        disp_advance();
        return 0x101;
    }
    return DISP_CALL(DISP_INFORMATION_KEY,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32)(key,a,b,c);
}

static void disp_after_refresh(void)
{
    if (!disp_save_attempts || !disp_active || !disp_custom_cycle()) return;
    z72_u32 now=DISP_CALL(0x1062e59du,z72_u32,void)();
    if (now-disp_changed_ms<400u || DISP_CALL(0x106355a1u,z72_u32,void)()) return;
    if (disp_preset_index==DISP_LIVE_PAGES ? !disp_information_visible() :
        (!disp_photo_lcd() || DISP_BYTE(0xb202be70u))) return;
    /* Do not start card I/O after SysC has requested shutdown. */
    if (DISP_BYTE(0xb2098509u) || DISP_BYTE(0xb2098521u) || DISP_BYTE(0xb20984e8u)) return;
    z72_u32 page=disp_preset_index;
    if (disp_save_page(page)) {
        disp_stored_preset=(int)page;
        disp_save_attempts=0;
    } else {
        --disp_save_attempts;
        disp_changed_ms=now;
    }
}

static z72_u32 disp_information_update(void)
{
    disp_update();
    if (DISP_BYTE(0xb1821b18u)!=15) return 0;
    z72_u32 result=DISP_CALL(DISP_INFORMATION_UPDATE,z72_u32,void)();
    disp_after_refresh();
    return result;
}

static void disp_horizon_white_balance(void)
{
    const z72_u32 widget=38;
    if (DISP_BYTE(0xb202be70u+0x19e)!=3 || DISP_BYTE(0xb202be70u+0x40) ||
        !disp_active || !disp_photo_lcd() || disp_preset_index>=DISP_LIVE_PAGES ||
        disp_stock(disp_preset_index) ||
        !(disp_components(disp_preset_index)&Z72_DISP_STATUS)) return;

    z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*widget);
    z72_u32 control=DISP_WORD(descriptor+0x2c);
    /* The native WB producer clears the two ordinary icon slots on page 3.
     * Restore their visibility and let the native updater select the glyphs. */
    if (DISP_BYTE(control+1) && DISP_BYTE(control+0x31)) return;
    /* The stock preset-specific path already has its own visibility rules. */
    z72_u32 wb=DISP_BYTE(0xb202be70u+0x18c);
    if (wb>=0x11 && wb<=0x16 && DISP_WORD(0xb202be70u+0x25c)) return;
    if (z72_display_work_pending() || !DISP_CALL(0x1052336bu,z72_u32,void)() ||
        DISP_CALL(0x1055503bu,z72_u32,z72_u32)(widget)) return;
    DISP_BYTE(control)=1;
    DISP_BYTE(control+1)=1;
    DISP_BYTE(control+0x30)=1;
    DISP_BYTE(control+0x31)=1;
    DISP_CALL(0x10555007u,void,z72_u32)(widget);
    DISP_CALL(0x10522ec9u,void,z72_u32)(widget);
    if (DISP_BYTE(control+1) && DISP_BYTE(control+0x31)) {
        DISP_CALL(0x10527591u,void,void)();
        if (!z72_display_work_pending() && z72_active_photo_output()==Z72_LCD_OUTPUT &&
            DISP_CALL(0x1052273fu,z72_u32,void)() && !z72_display_work_pending() &&
            z72_active_photo_output()==Z72_LCD_OUTPUT)
            DISP_CALL(0x105218bbu,void,void)();
    }
}

static void disp_after_live(void)
{
    disp_horizon_white_balance();
    disp_after_refresh();
}

static int disp_ready(void)
{
    if (DISP_WORD(DISP_INFORMATION_APP+0x14)!=DISP_INFORMATION_KEY ||
        DISP_WORD(DISP_INFORMATION_APP+0x1c)!=DISP_INFORMATION_UPDATE) return 0;
    for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
        z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*i);
        if (descriptor<0xb1800000u || descriptor>=0xb1830000u || (descriptor&3u)) return 0;
    }
    return 1;
}

static void disp_install(void)
{
    z72_lcd_presets_bind(disp_overlays);
    DISP_WORD(DISP_INFORMATION_APP+0x14)=(z72_u32)disp_information_key;
    DISP_WORD(DISP_INFORMATION_APP+0x1c)=(z72_u32)disp_information_update;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_disp={
    .setup=&disp_menu,.prepare_hooks=disp_ready,.install_hooks=disp_install,
    .load_settings=disp_load_settings,.reset_custom=disp_reset_custom,.consume_live_key=disp_key,.update_live=disp_update,
    .after_live=disp_after_live,.before_live_idle=disp_update,.after_live_idle=disp_after_refresh
};
