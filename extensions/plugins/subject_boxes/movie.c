/* SPDX-License-Identifier: MIT */
#include "movie.h"
#include "modules.h"
#include "af_reticle.h"
#include "../screenshots/screenshots.h"
#include "display_state.h"
#include "extension_settings.h"
#include "movie_menu.h"
#include "photo_af.h"
#include "raw_input.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)

/* Keep f2's physical switch numbers. The record key is never assignable. */
enum { SWITCH=Z72_F2_BUTTONS, SETTINGS=SWITCH+1, SWITCH_ROW=0x3920 };
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("G2AF",0x31463247u,0);
static u32 settings[SETTINGS],pending[Z72_F2_BUTTONS],native_busy=~0u;
static int g2_ready;
static const u32 properties[G2_NATIVE]={0x117c,0x117f,0x1182,0x1184};
static const u32 none[G2_NATIVE]={0x106cba7d,0x106cbdd9,0x106cbe97,0x106ca7b7};
static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }

static int valid(const u32 *words,u32 count)
{
    if (count!=SETTINGS || words[SWITCH]>1 || words[G2_REC]) return 0;
    for (u32 i=0;i<Z72_F2_BUTTONS;++i) {
        u32 v=words[i];
        if (v && v!=G2_SCREENSHOT && !(v>=G2_FIXED && v<G2_FIXED+G2_AREAS) &&
            !(v>G2_CYCLE && v<=G2_CYCLE+G2_MASK) &&
            !(v>G2_FOCUS && v<=G2_FOCUS+G2_FOCUS_MASK) &&
            !(v>=G2_DIRECTION && v<G2_DIRECTION+4)) return 0;
    }
    return 1;
}

static void load_settings(void)
{
    u32 words[SETTINGS];
    if (extension_settings_load_record(&file,words,SETTINGS,valid)==SETTINGS)
        for (u32 i=0;i<SETTINGS;++i) STORE(settings[i],words[i]);
}

int movie_boxes_switch(void) { return LOAD(settings[SWITCH]); }

u32 g2_native_value(u32 key) { return property(properties[key]); }

u32 g2_area_count(void) { return z72_feature_active(custom_wide_af) ? G2_AREAS : 8; }

/* Mask unavailable assignments at use time. Preserve the saved C1/C2 and
 * direction choices so they return when their providers are enabled. */
static u32 binding(u32 key)
{
    if (!g2_ready) return 0;
    u32 value=LOAD(settings[key]);
    if ((value&G2_KIND)==G2_DIRECTION && !z72_feature_active(subject_boxes)) return 0;
    if ((value&G2_KIND)==G2_FIXED && (value&G2_MASK)>=g2_area_count()) return 0;
    if ((value&G2_KIND)==G2_CYCLE) {
        u32 mask=value&((1u<<g2_area_count())-1);
        return mask ? G2_CYCLE|mask : 0;
    }
    return value==G2_SCREENSHOT && !z72_feature_active(screenshots) ? 0 : value;
}

u32 g2_binding(u32 key)
{
    return key<G2_NATIVE && property(properties[key]) ? 0 : binding(key);
}

/* G2 owns the bindings. The screenshot worker needs to start even on a
 * card with no photo screenshot assignment. */
static void sync_screenshots(void)
{
    if (!z72_feature_active(screenshots)) return;
    u32 mask=0;
    for (u32 i=0;i<Z72_F2_BUTTONS;++i)
        if (LOAD(settings[i])==G2_SCREENSHOT) mask|=1u<<i;
    screenshots_set_movie_buttons(mask);
}

int g2_save(u32 key,u32 binding)
{
    if (key>=SETTINGS || key==G2_REC) return 0;
    u32 words[SETTINGS];
    for (u32 i=0;i<SETTINGS;++i) words[i]=LOAD(settings[i]);
    u32 old=words[key];
    words[key]=binding;
    if (!valid(words,SETTINGS) || (binding!=old && !extension_settings_save_record(&file,words,SETTINGS,valid)))
        return 0;
    /* Nikon's None callbacks also release paired power-aperture assignments. */
    if (key<G2_NATIVE && binding && property(properties[key])) {
        CALL(none[key],void,void)();
        if (property(properties[key])) {
            words[key]=old;
            extension_settings_save_record(&file,words,SETTINGS,valid);
            return 0;
        }
    }
    STORE(settings[key],binding);
    if (old!=binding && (old==G2_SCREENSHOT || binding==G2_SCREENSHOT)) sync_screenshots();
    return 1;
}

int movie_boxes_view(void)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    /* The live display uses states 0..3 across movie standby and REC.
     * Keep the same AF session and direction routing when its layout changes. */
    return WORD(0xb25519b8u)==1u && WORD(0xb202f728u)==0xb1821b1cu &&
        !BYTE(0xb1821b18u) && !BYTE(0xb202be70u) && !WORD(0xb181dabcu) &&
        !BYTE(0xb202c016u) && BYTE(0xb202c017u)<=3u &&
        (menu<1 || menu>3) && (playback<1 || playback>3);
}

static int context(void)
{
    u32 output=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u,scene=BYTE(0xb181da91u);
    return movie_boxes_view() && ((output==1 && !scene) || (output==4 && scene==2));
}

/* Run after physical observers and before the stock task splits the packet.
 * Keep the source suppressed through release, even when a menu intervenes. */
static void map_input(u32 packet)
{
    enum { CONSUMED=0x80 };
    static unsigned char routed[Z72_F2_BUTTONS];
    struct z72_f2_directions directions={0};
    u32 busy=LOAD(native_busy);
    int live=busy!=~0u && context();
    u32 menu=BYTE(0xb1824f0cu);
    int movie_menu=WORD(0xb25519b8u)==1 && menu>=1 && menu<=3;
    for (u32 i=0;i<Z72_F2_BUTTONS;++i) {
        if (i==G2_REC) continue;
        /* Without g2 only the original direction keys may switch subjects. */
        if (!g2_ready && (i<Z72_F2_UP_BUTTON || i>Z72_F2_RIGHT_BUTTON)) continue;
        int down=z72_f2_held(packet,i),was=z72_f2_was_held(packet,i);
        if (!was) routed[i]=0;
        /* Preserve the rear keys for menu navigation and confirmation. */
        if (movie_menu && i<G2_NATIVE && binding(i)==G2_SCREENSHOT &&
            z72_f2_pressed(packet,i) && !g2_native_value(i)) {
            routed[i]=CONSUMED;
            screenshots_movie_press();
        } else if (live && z72_f2_pressed(packet,i)) {
            u32 value=(busy&(1u<<i)) ? 0 : binding(i);
            u32 logical=value ? Z72_F2_UP_BUTTON+(value&3u) : i;
            if (i==Z72_SUB_SELECTOR_CENTER && !value) {
                /* Keep the native key intact. Check the g2 role on the GUI task. */
                __atomic_fetch_add(&pending[i],1u,__ATOMIC_RELEASE);
            } else if (value && (value&G2_KIND)!=G2_DIRECTION) {
                routed[i]=CONSUMED;
                if (value==G2_SCREENSHOT) screenshots_movie_press();
                else __atomic_fetch_add(&pending[i],1u,__ATOMIC_RELEASE);
            } else if (logical>=Z72_F2_UP_BUTTON && logical<=Z72_F2_RIGHT_BUTTON) {
                if (z72_feature_active(subject_boxes) && movie_boxes_direction(logical)) routed[i]=CONSUMED;
                else if (value) routed[i]=logical;
            }
        }
        u32 route=routed[i];
        if (!route) continue;
        z72_f2_clear_key((u32 *)packet,i);
        if (route!=CONSUMED) {
            if (live && down) directions.held|=1u<<route;
            if (was) directions.previous|=1u<<route;
            if (!live) routed[i]=CONSUMED;
        }
        if (!down) routed[i]=0;
    }
    z72_f2_project_directions((u32 *)packet,&directions);
}

/* Order and setters from the eight movie menu rows at 0x117699d8. */
static const u32 setters[]={0x10599d65,0x10599d6f,0x10599d79,0x10599d93,
                            0x10599dad,0x10599dc7,0x10599de1,0x10599dfb};

static u32 current(void)
{
    u32 target=z72_photo_af_selected_target();
    if (target==Z72_AF_C1 || target==Z72_AF_C2) return 8+target-Z72_AF_C1;
    if (target) return G2_AREAS;
    u32 area=property(MOVIE_AF_AREA);
    if (area==1) return 0;
    if (area==3) return 1;
    if (area!=4 && area!=6) return G2_AREAS;
    u32 subject=property(area==4 ? MOVIE_AF_WIDE : MOVIE_AF_AUTO);
    return subject<=2 ? (area==4 ? 2u : 5u)+subject : G2_AREAS;
}

static void select_af(u32 value)
{
    u32 focus=property(MOVIE_AF_FOCUS);
    if (!movie_af_focus_supported(focus)) return;
    if ((value&G2_KIND)==G2_FOCUS) {
        /* C 1.70 rows 1b15..1b17 write 1, 2, 4 to c29 (10599506..10599520).
         * These are also the checkbox bits. Start after the actual mode. */
        u32 next=focus;
        do {
            next=next==4u ? 1u : next<<1;
            if (next==focus) return;
        } while (!(value&next));
        CALL(0x1063c7e1u,u32,u32,u32)(MOVIE_AF_FOCUS,next);
        return;
    }
    if (CALL(0x10580591u,u32,u32,u32)(0x69,0)) return;
    u32 now=current(),target=value&G2_MASK;
    if ((value&G2_KIND)==G2_CYCLE) {
        u32 mask=target;
        target=now;
        for (u32 i=0;i<G2_AREAS;++i) {
            if (++target>=G2_AREAS) target=0;
            if (mask&(1u<<target)) break;
        }
    } else if ((value&G2_KIND)!=G2_FIXED) return;
    if (target==now || target>=G2_AREAS) return;
    if (target>=8) {
        z72_photo_af_select(Z72_AF_MOVIE,Z72_AF_C1+target-8);
    } else if (z72_photo_af_leave_extensions(Z72_AF_MOVIE) && z72_af_bank()==Z72_AF_MOVIE) {
        CALL(setters[target],void,void)();
    }
}

static void update(void)
{
    static enum z72_inline_result input_hook;
    if (input_hook==Z72_INLINE_BUSY) input_hook=z72_raw_input_install();
    if (!context() || property(0x168c)!=1) {
        STORE(native_busy,~0u);
        for (u32 i=0;i<Z72_F2_BUTTONS;++i) if (LOAD(pending[i])) STORE(pending[i],0);
        return;
    }
    if (!g2_ready) {
        STORE(native_busy,0);
        return;
    }
    u32 busy=0;
    for (u32 i=0;i<G2_NATIVE;++i)
        if (binding(i) && property(properties[i])) busy|=1u<<i;
    STORE(native_busy,busy);
    for (u32 i=0;i<Z72_F2_BUTTONS;++i) {
        u32 presses=LOAD(pending[i]);
        if (!presses) continue;
        if (CALL(0x106355a1u,u32,void)()) return;
        if (!__atomic_compare_exchange_n(&pending[i],&presses,presses-1,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)) return;
        u32 value=g2_binding(i);
        if (value) select_af(value);
        else if (i==Z72_SUB_SELECTOR_CENTER && g2_native_value(i)==Z72_SELECT_CENTER_POINT &&
                 property(MOVIE_AF_AREA)==6 && movie_af_focus_supported(property(MOVIE_AF_FOCUS)) &&
                 z72_photo_af_selected_target()!=Z72_AF_TRACKING)
            z72_show_or_center_reticle();
        return;
    }
}

static void idle(void)
{
    if (WORD(0xb25519b8u)) {
        update();
        if (z72_feature_active(subject_boxes)) movie_boxes_update();
    }
}

static struct setup_switch_menu choice;
static const struct z72_feature_setup menu;
static u32 status(void) { return movie_boxes_switch() ? 0xd2u : 0xd1u; }
static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],SWITCH_ROW+!movie_boxes_switch());
}

static u32 save_switch(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    u32 row=*(volatile unsigned short *)(ROTATION_PAGE+0x16);
    if (WORD(ROTATION_PAGE+0x28)!=(u32)choice.header || row>1 || !g2_save(SWITCH,!row)) return 1;
    z72_movie_menu_refresh_status(&menu);
    return 0;
}

static const struct setup_switch_menu *prepare(u32 title,u32 *cell,u32 row,z72_open_setup_choice open)
{
    (void)cell;(void)row;(void)open;
    const z72_menu_callback actions[]={save_switch,save_switch};
    setup_switch_prepare(&choice,SWITCH_ROW,actions,init);
    choice.title[0]=title;
    choice.title[1]=1;
    return &choice;
}

static u32 open_switch(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return z72_setup_menu_open(choice.header,choice.callbacks);
}

static int visible(void) { return z72_feature_active(subject_boxes); }

static const struct z72_feature_setup menu={
    .visible=visible,
    .group=Z72_MOVIE_BOTTOM_GROUP,.labels={u"Wide-area subject switching",u"宽区域主体切换",u"寬區域主體切換"},
    .open=open_switch,.value=status,.prepare=prepare,
    .help_text={
        u"Switch between detected subjects\nin supported movie Wide-area AF\nmodes using the multi selector.",
        u"在支持的视频宽区域 AF 模式下，\n用多重选择器切换已识别的主体。",
        u"在支援的短片寬區域 AF 模式下，\n用多重選擇器切換已辨識的主體。",
    }
};

static void install(void)
{
    g2_ready=z72_feature_active(g2_controls) && g2_install();
    if (g2_ready) sync_screenshots();
    if (g2_ready || z72_feature_active(subject_boxes)) z72_raw_input_movie_route(map_input);
}

/* G2AF stores the video subject switch and assignments in a single record.
 * Keep inactive assignments intact when only the switch is being edited. */
const struct z72_feature z72_movie_af={
    .setup=&menu,.load_settings=load_settings,.install_hooks=install,
    .update_live=update,.before_live_idle=idle
};
