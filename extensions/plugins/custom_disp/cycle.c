/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "live_draw.h"
#include "live_frame.h"
#include "diagnostics.h"
#include "lcd_presets.h"
#include "display_state.h"
#include "photo_status.h"
#include "inline_call.h"
#define DISP_WORD(a) (*(volatile z72_u32 *)(a))
#define DISP_BYTE(a) (*(volatile unsigned char *)(a))
#define DISP_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define DISP_INFORMATION_APP 0xb1823598u
#define DISP_INFORMATION_KEY 0x104ea4cfu
#define DISP_INFORMATION_UPDATE 0x104ea8e9u
#define DISP_WIDGETS 64u
#define DISP_ISO_WIDGET 15u
#define DISP_COUNT_WIDGET 16u
#define DISP_WB_WIDGET 38u
#define DISP_COUNT_CONTROLS 0xb2bb1f88u
static enum z72_inline_result movie_time_hook;

static const struct z72_inline_site count_brackets_site={
    .site=0x10524924u,.original=0xbcb2f004u,.continuation=0x2011bd70u,.island=0x100ffb30u
};
static enum z72_inline_result count_brackets_hook;

static const struct z72_inline_site page3_draw_site={
    .site=0x104e1864u,.original=0xff6bf040u,.continuation=0xd0e52800u,.island=0x100ffb60u
};
static enum z72_inline_result page3_draw_hook;
static z72_u32 disp_page3_draw(void);

struct selection {
    z72_u32 preset,changed_ms,save_attempts;
    int stored;
};
static struct selection selections[DISP_TARGETS];

/* Native widget objects are shared, but their visibility masks and photo
 * page properties have separate LCD and EVF entries. Only the GUI owns them. */
enum layout_state { LAYOUT_FREE, LAYOUT_OWNED, LAYOUT_RESTORE_PAGE };
struct native_layout {
    z72_u32 masks[2][DISP_WIDGETS],key,saved_page,owned_page;
    enum layout_state state;
};
static struct native_layout layouts[DISP_TARGETS];
static enum disp_target active_target=DISP_TARGETS;
static z72_u32 page3_repaint_output;
static volatile z72_u32 disp_dirty[DISP_TARGETS];
static struct disp_refresh_stats {
    z72_u32 reused,partial,full,widgets;
} refresh_stats[DISP_MOVIE_LCD];
static int stock_evf_seen;
static z72_u32 stock_evf_visits,lcd_returns_reused,lcd_returns_refreshed;

enum disp_target disp_target_for(enum disp_mode mode,z72_u32 output)
{
    return (mode==DISP_MOVIE ? DISP_MOVIE_LCD : DISP_LCD)+(output==Z72_EVF_OUTPUT);
}

static z72_u32 page_property(enum disp_target target)
{
    /* 0x1055213a uses 0x3b15/16 for photos, 0x3b17/18 for movies. */
    return Z72_PHOTO_LCD_PAGE+target;
}

static z72_u32 mask_address(enum disp_target target,z72_u32 widget,z72_u32 bank)
{
    /* Each bank contains one word each for LCD, external display and EVF. */
    return DISP_WORD(0x1094aa24u+4*widget)+12*bank+((target&1) ? 12u : 4u);
}

static void disp_load_settings(void)
{
    disp_load_defaults();
    for (enum disp_target target=DISP_LCD;target<DISP_TARGETS;++target) {
        struct selection *sel=&selections[target];
        sel->stored=disp_load(target);
        sel->preset=sel->stored<0 ? 0u : (z72_u32)sel->stored;
    }
}

static void disp_select_page(enum disp_target target,z72_u32 page)
{
    struct selection *sel=&selections[target];
    __atomic_store_n(&sel->preset,page,__ATOMIC_RELEASE);
    /* Coalesce rapid presses. Only a GUI refresh may commit the selection. */
    sel->changed_ms=DISP_CALL(0x1062e59du,z72_u32,void)();
    sel->save_attempts=(int)page==sel->stored ? 0u : 2u;
}

static int disp_information_visible(void)
{
    return DISP_BYTE(0xb1821b18u)==15 && DISP_WORD(0xb202f764u)==DISP_INFORMATION_APP;
}

/* Also called by the display task. Use only reads here, no GUI calls. */
static z72_u32 live_context(enum disp_mode mode,z72_u32 output)
{
    z72_u32 menu=DISP_BYTE(0xb1824f0cu),playback=DISP_BYTE(0xb1828174u);
    if (DISP_WORD(0xb25519b8u)!=mode || DISP_WORD(0xb181dabcu) ||
        (menu>=1 && menu<=3) || (playback>=1 && playback<=3)) return 0;
    if (mode==DISP_PHOTO && output==Z72_LCD_OUTPUT && disp_information_visible()) return output;
    z72_u32 op=DISP_BYTE(0xb202be70u),state=DISP_BYTE(0xb202c017u);
    /* Keep the LCD preset's widget masks while the native Fn/dial
     * adjustments highlight AF or metering in the live view. */
    int adjustment=(op==Z72_LIVE_AF_ADJUST && (mode==DISP_MOVIE || output==Z72_LCD_OUTPUT)) ||
        (op==Z72_LIVE_METERING_ADJUST && mode==DISP_PHOTO && output==Z72_LCD_OUTPUT);
    if (DISP_BYTE(0xb1821b18u) || DISP_WORD(0xb202f728u)!=0xb1821b1cu ||
        (op!=0 && op!=2 && op!=5 && !adjustment) || DISP_BYTE(0xb202c016u) ||
        (mode==DISP_MOVIE ? state>3 : state!=0)) return 0;
    return output;
}

static enum disp_target disp_context(void)
{
    enum disp_mode mode=DISP_WORD(0xb25519b8u);
    if (mode>=DISP_MODES) return DISP_TARGETS;
    z72_u32 output=live_context(mode,z72_settled_output());
    return output ? disp_target_for(mode,output) : DISP_TARGETS;
}

/* Only on the GUI task. The native page setter consults property 0x168c
 * independently of the shooting word and the eye sensor during handoff. */
static int current_target(enum disp_target target)
{
    return target!=DISP_TARGETS && disp_context()==target &&
        DISP_CALL(0x1055213bu,z72_u32,void)()==page_property(target);
}

/* Prepare only photo masks before the native draw adopts its new scene.
 * Movie layout, input and paint callbacks always use the settled target. */
static enum disp_target layout_target(void)
{
    z72_u32 scene=DISP_BYTE(0xb181da91u);
    if (!z72_live_photo_ready() || (scene!=0 && scene!=2) || disp_information_visible())
        return disp_context();
    z72_u32 output=live_context(DISP_PHOTO,z72_routed_output());
    return output ? disp_target_for(DISP_PHOTO,output) : DISP_TARGETS;
}

static int layout_matches(enum disp_target target)
{
    return layout_target()==target && DISP_CALL(0x1055213bu,z72_u32,void)()==page_property(target);
}

/* Rendering callbacks can run outside the GUI task. Only read the settled
 * route and published layout, never the menu draft or a camera property. */
static z72_u32 display_options(void)
{
    enum disp_mode mode=DISP_WORD(0xb25519b8u);
    z72_u32 output=z72_settled_output();
    if (mode>=DISP_MODES || !output) return 0;
    enum disp_target target=disp_target_for(mode,output);
    if (!(disp_settings(target)&DISP_MASTER)) return disp_native_options(target);
    z72_u32 page=__atomic_load_n(&selections[target].preset,__ATOMIC_ACQUIRE);
    return disp_components(target,page);
}

static int disp_overlays(void)
{
    enum disp_target target=__atomic_load_n(&active_target,__ATOMIC_ACQUIRE);
    if (target==DISP_TARGETS || target!=disp_context()) return Z72_LCD_NATIVE;
    if (!(disp_settings(target)&DISP_MASTER)) return Z72_LCD_NATIVE;
    if (disp_information_visible()) return 0;
    z72_u32 page=__atomic_load_n(&selections[target].preset,__ATOMIC_ACQUIRE);
    if (page>=DISP_LIVE_PAGES) return Z72_LCD_NATIVE;
    z72_u32 layout=disp_components(target,page);
    return (int)(layout&DISP_GRID_MASK) |
           (layout&DISP_HISTOGRAM ? Z72_LCD_HISTOGRAM : 0) |
           (layout&DISP_HIGHLIGHTS ? Z72_LCD_HIGHLIGHTS : 0);
}

/* Capture can temporarily invalidate the HUD snapshot without leaving the
 * photo LCD app. Keep the grid policy tied to the selected preset. */
static int disp_photo_lcd_grid(void)
{
    if (!z72_live_photo_ready() || DISP_BYTE(0xb181da91u) ||
        (DISP_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=Z72_LCD_OUTPUT ||
        DISP_WORD(0xb181b484u)!=Z72_LCD_OUTPUT || DISP_BYTE(0xb180854cu) ||
        DISP_BYTE(0xb1821b18u) || DISP_WORD(0xb202f728u)!=0xb1821b1cu ||
        DISP_WORD(0xb181dabcu) || !(disp_settings(DISP_LCD)&DISP_MASTER)) return Z72_LCD_NATIVE;
    z72_u32 menu=DISP_BYTE(0xb1824f0cu),playback=DISP_BYTE(0xb1828174u);
    if ((menu>=1 && menu<=3) || (playback>=1 && playback<=3)) return Z72_LCD_NATIVE;
    z72_u32 page=__atomic_load_n(&selections[DISP_LCD].preset,__ATOMIC_ACQUIRE);
    return page<DISP_LIVE_PAGES ? (int)z72_lcd_grid_style(disp_components(DISP_LCD,page)) : Z72_LCD_NATIVE;
}

static void disp_count_brackets(void)
{
    /* The native count callback still enables subcontrols 1-4 when the
     * count is masked out. Hide them after the producer, including on
     * the first draw with newly created controls. */
    DISP_CALL(0x1052928du,void,void)();
    enum disp_target target=__atomic_load_n(&active_target,__ATOMIC_ACQUIRE);
    if (target>=DISP_MOVIE_LCD || disp_context()!=target || disp_information_visible()) return;
    z72_u32 page=__atomic_load_n(&selections[target].preset,__ATOMIC_ACQUIRE);
    if (page>=DISP_LIVE_PAGES || !(disp_settings(target)&DISP_MASTER) ||
        (disp_components(target,page)&DISP_STATUS)) return;

    z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*DISP_COUNT_WIDGET);
    if (DISP_WORD(descriptor+0x2c)!=DISP_COUNT_CONTROLS) return;
    for (z72_u32 i=1;i<=4;++i) {
        z72_u32 object=DISP_WORD(DISP_COUNT_CONTROLS+48*i+0x24);
        if (object>=0xb1800000u && object<=0xc0000000u-0x50u && !(object&3u))
            DISP_CALL(0x106361b7u,void,z72_u32,z72_u32)(object,0);
    }
}

void disp_settings_changed(enum disp_target target)
{
    __atomic_store_n(&disp_dirty[target],1,__ATOMIC_RELEASE);
}

static z72_u32 disp_next(enum disp_target target,z72_u32 start)
{
    const z72_u32 count=disp_choices(target);
    for (z72_u32 i=1;i<=count;++i) {
        z72_u32 page=start+i;
        if (page>=count) page-=count;
        z72_u32 bit=disp_page_bit(page);
        if (disp_settings(target)&bit) return page;
    }
    return 0; /* Configuration validation keeps at least one page enabled. */
}

static const unsigned char information_groups[DISP_WIDGETS]={
    [10]=DISP_SHUTTER,[11]=DISP_APERTURE,[DISP_ISO_WIDGET]=DISP_ISO,
    [5]=DISP_MODE,[53]=DISP_RELEASE,[2]=DISP_FOCUS,[3]=DISP_FOCUS,
    [6]=DISP_STATUS,[7]=DISP_STATUS,[8]=DISP_STATUS,[9]=DISP_STATUS,
    [13]=DISP_STATUS,[DISP_COUNT_WIDGET]=DISP_STATUS,[17]=DISP_STATUS,
    [26]=DISP_STATUS,[27]=DISP_STATUS,[34]=DISP_STATUS,[DISP_WB_WIDGET]=DISP_STATUS,
    [40]=DISP_STATUS,[41]=DISP_STATUS,[44]=DISP_STATUS,[46]=DISP_STATUS,
    [48]=DISP_STATUS,[50]=DISP_STATUS,[52]=DISP_STATUS,[60]=DISP_FOCAL};

/* The movie meter is widget 25 (68 layers at 0xb2bb2948). Keep recording
 * time, REC, card status and warning widgets under native control. */
static z72_u32 widget_group(enum disp_mode mode,z72_u32 widget)
{
    /* The native +/- icon follows Other info. A selected readout also
     * needs the icon when all the other status indicators are hidden. */
    if (widget==DISP_EV_WIDGET) return DISP_STATUS|DISP_EV;
    if (mode==DISP_MOVIE) {
        if (widget==DISP_COUNT_WIDGET) return 0;
        if (widget==25) return DISP_AUDIO;
        if (widget==24 || widget==28 || widget==29 || widget==35 || widget==36 ||
            widget==39 || widget==42) return DISP_RELEASE; /* Movie info replaces release mode. */
    }
    return information_groups[widget];
}

int disp_exposure_active(enum disp_target target)
{
    if (!(disp_settings(target)&DISP_MASTER)) return (disp_native_options(target)&DISP_EV)!=0;
    z72_u32 preset=__atomic_load_n(&selections[target].preset,__ATOMIC_ACQUIRE);
    return (disp_components(target,preset)&DISP_EV)!=0;
}

int disp_exposure_page(enum disp_mode mode)
{
    z72_u32 output=live_context(mode,z72_settled_output());
    if (!output || disp_information_visible() || DISP_BYTE(0xb202be70u+0x40)!=mode) return 0;
    enum disp_target target=disp_target_for(mode,output);
    if (!disp_exposure_active(target)) return 0;
    z72_u32 page=DISP_BYTE(0xb202be70u+0x19e);
    if (!(disp_settings(target)&DISP_MASTER)) return mode==DISP_MOVIE || page==0;
    if (__atomic_load_n(&active_target,__ATOMIC_ACQUIRE)!=target ||
        (page!=0 && page!=3 && !(mode==DISP_MOVIE && page==2))) return 0;
    return 1;
}

/* C 1.70's layout pass propagates dirty controls to intersecting widgets
 * at 0x1055733e, then resolves masks at 0x1052329c. Leave visibility,
 * saved visibility and any pending native redraws under its control. */
static z72_u32 disp_mark_changed(const z72_u32 changed[2])
{
    z72_u32 marked=0;
    for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
        if (!(changed[i/32]&(1u<<(i%32)))) continue;
        z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*i);
        z72_u32 control=DISP_WORD(descriptor+0x2c),count=DISP_BYTE(descriptor+0x28);
        int visible=0;
        for (z72_u32 j=0;j<count;++j,control+=0x30) {
            if (!DISP_BYTE(control+1) && !DISP_BYTE(control+2)) continue;
            DISP_BYTE(control)=1;
            visible=1;
        }
        if (!visible) continue;
        DISP_CALL(0x10555007u,void,z72_u32)(i);
        ++marked;
    }
    return marked;
}

/* Layout 0x10522ec8 selects bits 0..3 for photos, 4..7 for movie
 * standby and 8..11 during recording. Never copy one bank into another. */
static z72_u32 mask_bits(enum disp_mode mode)
{
    return mode==DISP_MOVIE ? 0xdd0u : 0x09u;
}

static void deactivate(void)
{
    page3_repaint_output=0;
    __atomic_store_n(&active_target,DISP_TARGETS,__ATOMIC_RELEASE);
}

/* Keep only enabled photo layouts across an eye-sensor handoff. A movie
 * transition restores both photo properties, including the inactive one. */
static int release_layouts(enum disp_target next)
{
    int ready=1,refresh=0;
    if (active_target!=DISP_TARGETS && (next==DISP_TARGETS || !(disp_settings(next)&DISP_MASTER) ||
        (next!=active_target && (next>=DISP_MOVIE_LCD || active_target>=DISP_MOVIE_LCD))))
        deactivate();
    for (enum disp_target t=DISP_LCD;t<DISP_TARGETS;++t) {
        struct native_layout *n=&layouts[t];
        if (n->state==LAYOUT_FREE) continue;
        if (n->state==LAYOUT_OWNED) {
            if ((next==t || (t<DISP_MOVIE_LCD && next<DISP_MOVIE_LCD)) &&
                (disp_settings(t)&DISP_MASTER)) continue;
            enum disp_mode mode=disp_mode_for(t);
            for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
                if (!widget_group(mode,i)) continue;
                for (z72_u32 bank=0;bank<2;++bank) {
                    z72_u32 addr=mask_address(t,i,bank);
                    DISP_WORD(addr)=(DISP_WORD(addr)&~mask_bits(mode))|n->masks[bank][i];
                }
            }
            __asm__ volatile("dmb sy" ::: "memory");
            n->state=LAYOUT_RESTORE_PAGE;
            refresh=1;
        }
        z72_u32 property=page_property(t);
        z72_u32 page=DISP_CALL(0x1063c7d5u,z72_u32,z72_u32)(property);
        if (page==n->owned_page && page!=n->saved_page &&
            !DISP_CALL(0x1063c7e1u,z72_u32,z72_u32,z72_u32)(property,n->saved_page)) {
            ready=0;
            continue;
        }
        n->state=LAYOUT_FREE;
    }
    if (refresh) DISP_CALL(0x10554cf9u,void,void)();
    return ready;
}

static void disp_restore(void)
{
    stock_evf_seen=0;
    release_layouts(DISP_TARGETS);
}

static int disp_shutting_down(void)
{
    return DISP_BYTE(0xb2098509u) || DISP_BYTE(0xb2098521u) || DISP_BYTE(0xb20984e8u);
}

static void disp_update(void)
{
    if (disp_shutting_down()) {
        disp_restore();
        return;
    }
    enum disp_target target=layout_target();
    if (target==DISP_TARGETS || !layout_matches(target)) {
        if (!z72_live_photo_ready() || !z72_output_switching()) disp_restore();
        return;
    }
    enum disp_mode mode=disp_mode_for(target);
    if (mode==DISP_PHOTO && z72_live_photo_ready()) {
        if (page3_draw_hook==Z72_INLINE_BUSY)
            page3_draw_hook=z72_inline_call_install(&page3_draw_site,(z72_u32)disp_page3_draw);
        z72_live_frame_install();
    }
    if (!release_layouts(target)) return;
    if (!(disp_settings(target)&DISP_MASTER)) {
        if (target!=DISP_EVF || !(disp_settings(DISP_LCD)&DISP_MASTER)) stock_evf_seen=0;
        else if (!stock_evf_seen && disp_context()==target) {
            stock_evf_seen=1;
            __atomic_fetch_add(&stock_evf_visits,1,__ATOMIC_RELAXED);
        }
        return;
    }
    if (target!=DISP_LCD) stock_evf_seen=0;
    if (mode==DISP_MOVIE ? DISP_CALL(0x106355a1u,z72_u32,void)() : z72_display_work_pending()) return;
    enum disp_target previous=active_target;
    struct native_layout *native=&layouts[target];
    int arriving=previous!=target;
    int handoff=mode==DISP_PHOTO && arriving && (previous<DISP_MOVIE_LCD || native->state==LAYOUT_OWNED);
    if (arriving && DISP_BYTE(0xb202be70u)) return;
    z72_u32 page=DISP_CALL(0x1063c7d5u,z72_u32,z72_u32)(page_property(target));
    if (page>=(target==DISP_LCD ? 5u : 4u) || !layout_matches(target)) {
        disp_restore();
        return;
    }
    if (native->state!=LAYOUT_OWNED) {
        for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
            if (!widget_group(mode,i)) continue;
            for (z72_u32 bank=0;bank<2;++bank)
                native->masks[bank][i]=DISP_WORD(mask_address(target,i,bank))&mask_bits(mode);
        }
        native->key=0xffffffffu;
        native->state=LAYOUT_OWNED;
        native->saved_page=page; native->owned_page=page;
    } else if (page!=native->owned_page) {
        /* Live view can reopen on a stock page. Save it for the next exit
         * and reapply the still-selected custom preset in this GUI pass. */
        native->saved_page=page;
        native->owned_page=page;
        native->key=0xffffffffu;
    }
    if (arriving)
        __atomic_store_n(&active_target,target,__ATOMIC_RELEASE);
    z72_u32 preset=selections[target].preset;
    z72_u32 bit=disp_page_bit(preset);
    if (!(disp_settings(target)&bit)) {
        preset=disp_next(target,preset);
        disp_select_page(target,preset);
    }
    int information=target==DISP_LCD && preset==DISP_LIVE_PAGES;
    z72_u32 layout=information ? 0 : disp_components(target,preset);
    z72_u32 base=information ? 4u : (layout&DISP_HORIZON) ? 3u : 0u;
    if (mode==DISP_MOVIE && base==0 && (layout&DISP_HISTOGRAM)) base=2;
    z72_u32 groups=layout&(DISP_INFO_MASK|DISP_AUDIO|DISP_EV);
    /* Holding ISO must reveal only ISO, independent of the other fields. */
    z72_u32 iso_adjust=!information && DISP_BYTE(0xb202be70u)==5;
    z72_u32 key=(iso_adjust<<16)|(preset<<17)|groups;
    z72_u32 dirty=__atomic_exchange_n(&disp_dirty[target],0,__ATOMIC_ACQ_REL);
    z72_u32 changed[2]={0,0};
    int same_page=handoff && z72_live_photo_ready() && !dirty && !information && page==base &&
        DISP_BYTE(0xb202be70u+0x19e)==base && DISP_BYTE(0xb202c1f4u+0x19e)==base;
    int refresh=key!=native->key || dirty;
    if (refresh || arriving) {
        /* Explicit ordinary status groups only. Unidentified controls,
         * always-visible warnings and the separate AF layer stay native. */
        for (z72_u32 i=0;i<DISP_WIDGETS;++i) {
            z72_u32 ordinary=widget_group(mode,i);
            if (!ordinary) continue;
            /* Snapshot +0x300 selects the second bank during the observed
             * AF operation. Leave the other outputs and third bank native. */
            for (z72_u32 bank=0;bank<2;++bank) {
                z72_u32 mask=native->masks[bank][i];
                if (!information) {
                    z72_u32 visible=(groups&ordinary) || (iso_adjust && i==DISP_ISO_WIDGET);
                    if (!visible) mask=0;
                    else if (mode==DISP_PHOTO) mask=(mask&1u) ? 0x09u : 0u;
                    /* Only extend WB where the timer uses the standard row. */
                    else if (i!=DISP_WB_WIDGET ||
                             (target==DISP_MOVIE_LCD && movie_time_hook==Z72_INLINE_READY))
                        mask=((mask&0x10u) ? 0xd0u : 0u)|((mask&0x100u) ? 0xd00u : 0u);
                }
                z72_u32 addr=mask_address(target,i,bank);
                z72_u32 current=DISP_WORD(addr);
                /* Control objects are shared even when both sets of masks
                 * are cached. Compare the outgoing page as well as repairs. */
                if (same_page) {
                    z72_u32 old=previous<DISP_MOVIE_LCD ? DISP_WORD(mask_address(previous,i,bank)) : current;
                    if (((old^mask)|(current^mask))&(1u<<base)) changed[i/32]|=1u<<(i%32);
                }
                if ((current&mask_bits(mode))!=mask) {
                    DISP_WORD(addr)=(current&~mask_bits(mode))|mask;
                    refresh=1;
                }
            }
        }
        __asm__ volatile("dmb sy" ::: "memory");
        if (mode==DISP_MOVIE) {
            native->key=key;
            DISP_CALL(0x10554cf9u,void,void)();
        }
    }
    /* The setter reselects its property internally. Do not feed a page
     * from this profile to a different output or shooting mode. */
    if (!layout_matches(target)) {
        disp_restore();
        return;
    }
    if (page!=base) {
        if (!DISP_CALL(0x105543bbu,z72_u32,z72_u32)(base)) {
            /* The native OSD setter writes its snapshot before the property.
             * Roll back through the same API if the property write fails. */
            if (layout_matches(target))
                DISP_CALL(0x105543bbu,z72_u32,z72_u32)(native->owned_page);
            disp_restore();
            return;
        }
        native->owned_page=base;
        if (mode==DISP_MOVIE) DISP_CALL(0x10554cf9u,void,void)();
        refresh=1;
    }
    if (mode==DISP_MOVIE) return;
    if (layout_target()!=target) {
        native->key=0xffffffffu;
        return;
    }
    struct disp_refresh_stats *stats=&refresh_stats[target];
    z72_u32 marked=0;
    /* A handoff on the same live page can repair the destination masks
     * without inverting the entire 0x384-byte native snapshot. */
    int partial=same_page && (refresh || changed[0] || changed[1]) &&
        !DISP_CALL(0x10632495u,z72_u32,void)() && !z72_display_work_pending();
    int full=refresh && !partial;
    if (refresh) native->key=key;
    if (partial) marked=disp_mark_changed(changed);
    if (full) {
        DISP_CALL(0x10554cf9u,void,void)();
        z72_photo_status_invalidate();
    }
    if (handoff) {
        z72_u32 *counter=full ? &stats->full : marked ? &stats->partial : &stats->reused;
        __atomic_fetch_add(counter,1,__ATOMIC_RELAXED);
        if (marked) __atomic_fetch_add(&stats->widgets,marked,__ATOMIC_RELAXED);
    }
    if (stock_evf_seen && target==DISP_LCD) {
        stock_evf_seen=0;
        z72_u32 *counter=(full || marked) ? &lcd_returns_refreshed : &lcd_returns_reused;
        __atomic_fetch_add(counter,1,__ATOMIC_RELAXED);
    }
    if (arriving) page3_repaint_output=handoff && base==3 ? z72_routed_output() : 0;
    if (disp_context()!=target) return;
    if (target!=DISP_LCD) return;
    /* Page four is a native app transition, not just an OSD property. Retry on
     * the next idle update if the stock controller is temporarily blocked. */
    if (information && !disp_information_visible() && !DISP_BYTE(0xb202be70u))
        DISP_CALL(0x1061ff63u,void,z72_u32)(0xb1821b1cu);
    else if (!information && disp_information_visible())
        DISP_CALL(0x105af219u,void,z72_u32,z72_u32,z72_u32)(DISP_INFORMATION_APP,4,0x100000);
}

static z72_u32 disp_page3_draw(void)
{
    /* The first two native draws have succeeded at this call site. Leave
     * the extra page-3 paint dirty for the next live refresh. */
    z72_u32 output=page3_repaint_output;
    if (output && z72_live_photo_ready() && output==z72_settled_output() && disp_context()==active_target) {
        page3_repaint_output=0;
        if (!DISP_BYTE(0xb202be70u) && DISP_BYTE(0xb202be70u+0x19e)==3 &&
            !DISP_BYTE(0xb202be70u+0x1a6)) return 1;
    }
    return DISP_CALL(0x1052273fu,z72_u32,void)();
}

static z72_u32 disp_can_change(enum disp_target target)
{
    /* Input ownership must not depend on the renderer being idle, or on an
     * earlier GUI pass having installed our layout. Consume the eligible DISP
     * request now; disp_update applies it when rendering can proceed. */
    if (!current_target(target) || DISP_BYTE(0xb202be70u) ||
        !(disp_settings(target)&DISP_MASTER)) return 0;
    /* Match the actual OSD/DISP handler (0x105543d3), rather than the zoom
     * handler's operation flags. Rendering-busy checks belong to disp_update. */
    if (disp_information_visible()) {
        z72_u32 state=DISP_BYTE(0xb2030091u)&63u;
        if (state==2 || state==5) return 0;
    } else {
        if (DISP_CALL(0x10630d23u,z72_u32,void)()==1) return 0;
        z72_u32 monitor=DISP_CALL(0x10631501u,z72_u32,void)();
        if (disp_mode_for(target)==DISP_PHOTO && (monitor==3 || monitor==4) &&
            (!DISP_CALL(0x1069577du,z72_u32,void)() || DISP_CALL(0x1063192du,z72_u32,void)())) return 0;
    }
    if (!DISP_CALL(0x1061dd6du,z72_u32,z72_u32)(0x2a) &&
        (DISP_CALL(0x1061dd6du,z72_u32,z72_u32)(2) ||
         !DISP_CALL(0x10631f23u,z72_u32,void)())) return 0;
    return !DISP_CALL(0x10633d5du,z72_u32,void)() &&
           !DISP_CALL(0x10633d45u,z72_u32,void)();
}

static void disp_advance(enum disp_target target)
{
    z72_u32 current=selections[target].preset;
    z72_u32 next=disp_next(target,current);
    if (next==current || target!=disp_context()) return;
    disp_select_page(target,next);
    disp_settings_changed(target);
    disp_update();
}

static int disp_key(z72_u32 key,z72_u32 *result)
{
    if (key!=0x28) return 0;
    enum disp_target target=disp_context();
    if (target==DISP_TARGETS) return 0;
    disp_update();
    if (!disp_can_change(target)) return 0;
    disp_advance(target);
    *result=0x101;
    return 1;
}

static z72_u32 disp_information_key(z72_u32 key,z72_u32 a,z72_u32 b,z72_u32 c)
{
    if (key==0x28 && disp_information_visible() && disp_can_change(DISP_LCD)) {
        disp_advance(DISP_LCD);
        return 0x101;
    }
    return DISP_CALL(DISP_INFORMATION_KEY,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32)(key,a,b,c);
}

static void disp_after_refresh(void)
{
    page3_repaint_output=0;
    enum disp_target target=active_target;
    if (target==DISP_TARGETS || target!=disp_context()) return;
    /* Defer page persistence while the movie writer is active. */
    if (disp_mode_for(target)==DISP_MOVIE && DISP_BYTE(0xb202c017u)) return;
    struct selection *sel=&selections[target];
    if (!sel->save_attempts || !(disp_settings(target)&DISP_MASTER)) return;
    z72_u32 now=DISP_CALL(0x1062e59du,z72_u32,void)();
    if (now-sel->changed_ms<400u || DISP_CALL(0x106355a1u,z72_u32,void)()) return;
    if (sel->preset==DISP_LIVE_PAGES ? !disp_information_visible() :
        (disp_information_visible() || DISP_BYTE(0xb202be70u))) return;
    /* Do not start card I/O after SysC has requested shutdown. */
    if (DISP_BYTE(0xb2098509u) || DISP_BYTE(0xb2098521u) || DISP_BYTE(0xb20984e8u)) return;
    z72_u32 page=sel->preset;
    if (disp_save_page(target,page)) {
        sel->stored=(int)page;
        sel->save_attempts=0;
    } else {
        --sel->save_attempts;
        sel->changed_ms=now;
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

/* C 1.70 hides the two normal WB layers unconditionally on horizon page 3.
 * Reconcile visibility before the native exclusion and dirty checks. Repainting
 * after submission would show one frame without WB on each refresh. */
static const struct z72_inline_site wb_visibility_site={
    .site=0x1055ac2au,.original=0xfa06f7fau,.continuation=0x41f0e8bdu,.island=0x100ffea8u
};
static enum z72_inline_result wb_visibility_hook;

static void disp_horizon_white_balance(z72_u32 widget)
{
    enum disp_target target=active_target;
    if (widget!=DISP_WB_WIDGET || target==DISP_TARGETS || disp_context()!=target || disp_information_visible()) return;
    z72_u32 preset=selections[target].preset;
    if (DISP_BYTE(0xb202be70u+0x19e)!=3 || DISP_BYTE(0xb202be70u+0x40)!=disp_mode_for(target) ||
        preset>=DISP_LIVE_PAGES ||
        !(disp_settings(target)&DISP_MASTER) || !(disp_components(target,preset)&DISP_STATUS)) return;

    z72_u32 descriptor=DISP_WORD(0x1094aa24u+4*widget);
    z72_u32 control=DISP_WORD(descriptor+0x2c);
    if (control!=0xb181fc0cu) return;
    if (DISP_BYTE(control+1) && DISP_BYTE(control+0x31)) return;
    /* The stock preset-specific path already has its own visibility rules. */
    z72_u32 wb=DISP_BYTE(0xb202be70u+0x18c);
    if (wb>=0x11 && wb<=0x16 && DISP_WORD(0xb202be70u+0x25c)) return;
    DISP_BYTE(control+1)=1;
    DISP_BYTE(control+0x31)=1;
}

static z72_u32 disp_wb_visibility(z72_u32 widget)
{
    disp_horizon_white_balance(widget);
    return DISP_CALL(0x1055503bu,z72_u32,z72_u32)(widget);
}

/* Widget 23 has two sets of eight controls. The standard LCD row is
 * beside the movie format. Pages 2/3 use the top row occupied by WB. */
static const struct z72_inline_site movie_time_site={
    .site=0x1055940au,.original=0xfe57f7ffu,.continuation=0x482bb158u,.island=0x100ffb38u
};

static z72_u32 disp_movie_time_row(void)
{
    z72_u32 page=DISP_BYTE(0xb202be70u+0x19e);
    if (active_target!=DISP_MOVIE_LCD || (page!=2 && page!=3) ||
        DISP_BYTE(0xb202be70u+0x40)!=DISP_MOVIE || disp_context()!=DISP_MOVIE_LCD)
        return DISP_CALL(0x105590bdu,z72_u32,void)();

    /* 0x105592de can clear both sets in standby before selecting the
     * row. Restore only the standard set's visibility. The native tail
     * handles the other set, blinking, exclusions and text submission. */
    z72_u32 control=DISP_WORD(DISP_WORD(0x1094aa24u+4*23)+0x2c);
    if (!DISP_BYTE(control+1) && !DISP_BYTE(control+8*0x30+1))
        for (z72_u32 i=0;i<8;++i) DISP_BYTE(control+i*0x30+1)=1;
    return 1;
}

static void disp_before_live(void)
{
    if (count_brackets_hook==Z72_INLINE_BUSY)
        count_brackets_hook=z72_inline_entry_install(&count_brackets_site,(z72_u32)disp_count_brackets);
    if (wb_visibility_hook==Z72_INLINE_BUSY)
        wb_visibility_hook=z72_inline_call_install(&wb_visibility_site,(z72_u32)disp_wb_visibility);
    if (movie_time_hook==Z72_INLINE_BUSY && disp_context()==DISP_MOVIE_LCD &&
        (disp_settings(DISP_MOVIE_LCD)&DISP_MASTER)) {
        movie_time_hook=z72_inline_call_install(&movie_time_site,(z72_u32)disp_movie_time_row);
        if (movie_time_hook==Z72_INLINE_READY) disp_settings_changed(DISP_MOVIE_LCD);
    }
    disp_update();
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
    z72_lcd_presets_bind(disp_overlays,display_options);
    z72_lcd_bind_photo_grid(disp_photo_lcd_grid);
    DISP_WORD(DISP_INFORMATION_APP+0x14)=(z72_u32)disp_information_key;
    DISP_WORD(DISP_INFORMATION_APP+0x1c)=(z72_u32)disp_information_update;
}

static void disp_handoff_collect(struct z72_diagnostic_log *log)
{
    z72_lcd_first_frame_collect(log);
    z72_live_draw_collect(log);
    for (enum disp_target t=DISP_LCD;t<DISP_MOVIE_LCD;++t) {
        const struct disp_refresh_stats *s=&refresh_stats[t];
        z72_diagnostics_u32(log,t==DISP_LCD ? "lcd_disp_reused" : "evf_disp_reused",__atomic_load_n(&s->reused,__ATOMIC_RELAXED));
        z72_diagnostics_u32(log,t==DISP_LCD ? "lcd_disp_partial" : "evf_disp_partial",__atomic_load_n(&s->partial,__ATOMIC_RELAXED));
        z72_diagnostics_u32(log,t==DISP_LCD ? "lcd_disp_full" : "evf_disp_full",__atomic_load_n(&s->full,__ATOMIC_RELAXED));
        z72_diagnostics_u32(log,t==DISP_LCD ? "lcd_disp_widgets" : "evf_disp_widgets",__atomic_load_n(&s->widgets,__ATOMIC_RELAXED));
    }
    z72_diagnostics_u32(log,"stock_evf_visits",__atomic_load_n(&stock_evf_visits,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"lcd_returns_reused",__atomic_load_n(&lcd_returns_reused,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"lcd_returns_refreshed",__atomic_load_n(&lcd_returns_refreshed,__ATOMIC_RELAXED));
}

static const struct z72_diagnostics_source disp_handoff_diagnostics={
    .section="lcd_first_frame",.collect=disp_handoff_collect,
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_disp={
    .setup=&disp_menu,.menu_input=&disp_input,.prepare_hooks=disp_ready,.install_hooks=disp_install,
    .load_settings=disp_load_settings,.reset_custom=disp_reset_photo,.consume_live_key=disp_key,.update_live=disp_before_live,
    .after_live=disp_after_refresh,.before_live_idle=disp_before_live,.after_live_idle=disp_after_refresh,
    .diagnostics=&disp_handoff_diagnostics
};
