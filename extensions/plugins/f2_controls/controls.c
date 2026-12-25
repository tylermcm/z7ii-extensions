/* SPDX-License-Identifier: MIT */
#include "f2_menu.h"
#include "display_state.h"
#include "extension_settings.h"
#include "live_hooks.h"
#include "menu_font.h"
#include "menu_fallback_glyphs.h"
#include "native.h"
#include "rear_highlights.h"

typedef z72_u32 u32;
enum {
    PLAY=1, RELEASE=2, PLAY_LABEL=0x3fd, RELEASE_LABEL=0x45f,
    PLAY_ICON=0x133a, RELEASE_ICON=0x1303, DELETE_ICON=0x186,
    PLAY_MASK=2, DELETE_MASK=0x4000, RELEASE_MASK=0x08000000,
    R1_BUTTONS=7, NAV_RELEASE_SHIFT=16,
    UP_ICON=0xe7, DOWN_ICON=0xe5, LEFT_ICON=0xe6, RIGHT_ICON=0xe4, OK_ICON=0x691,
    REAR_COVER_IMAGE=Z72_F2_LEGACY_EXTRA_BUTTONS, RELEASE_BUTTON_IMAGE, NAV_HIGHLIGHT_IMAGE,
    GROUP=0x18/4, FACTORY_LABEL=Z72_F2_EXTRA_BUTTONS, DIAL_LABEL=FACTORY_LABEL+1,
    OVERFLOW_LABEL=DIAL_LABEL+1
};

static u32 assignments;

static int valid(u32 word)
{
    /* Fn1 and Fn2 already have the C 1.70 native Playback assignment. */
    return !(word>>(NAV_RELEASE_SHIFT+Z72_F2_NAV_BUTTONS)) && !(word&3u);
}

static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("F2KEYS",0x31324b46u,valid);

static void load(void)
{
    z72_fn_load();
    int word=extension_settings_select(&settings);
    __atomic_store_n(&assignments,word<0 ? 0u : (u32)word,__ATOMIC_RELEASE);
}

static u32 assignment_bit(u32 button,u32 function)
{
    /* Bits 0..13 retain the R1 playback and release assignments. */
    if (button>=Z72_F2_UP_BUTTON)
        return function==RELEASE ? 1u<<(NAV_RELEASE_SHIFT+button-Z72_F2_UP_BUTTON) : 0;
    u32 index=button==Z72_F2_DELETE_BUTTON ? 2*R1_BUTTONS+function-1 : (function-1)*R1_BUTTONS+button;
    return 1u<<index;
}

static u32 target(u32 button,u32 function)
{
    return !!(__atomic_load_n(&assignments,__ATOMIC_ACQUIRE)&assignment_bit(button,function));
}

static int save(u32 button,u32 function,int enabled)
{
    u32 old=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    u32 bit=assignment_bit(button,function);
    u32 next=enabled ? old|bit : old&~bit;
    if (next==old) return 1;
    if (!extension_settings_save(&settings,next)) return 0;
    __atomic_store_n(&assignments,next,__ATOMIC_RELEASE);
    return 1;
}

static u32 play_target(u32 button) { return target(button,PLAY); }
static u32 release_target(u32 button) { return target(button,RELEASE); }
static int save_play(u32 button,u32 target) { return save(button,PLAY,target!=0); }
static int save_release(u32 button,u32 target) { return save(button,RELEASE,target!=0); }
static u32 play_icon(u32 target) { (void)target; return PLAY_ICON; }
static u32 release_icon(u32 target) { (void)target; return RELEASE_ICON; }
static u32 play_name(u32 target) { (void)target; return PLAY_LABEL; }
static u32 release_name(u32 target) { (void)target; return RELEASE_LABEL; }

static const struct z72_f2_action release_action={
    .title=RELEASE_LABEL,.target=release_target,.save=save_release,.icon=release_icon,.name=release_name,
    .next=&z72_fn_action
};
static const struct z72_f2_action play_action={
    .title=PLAY_LABEL,.target=play_target,.save=save_play,.icon=play_icon,.name=play_name,
    .next=&release_action,.buttons=((1u<<Z72_F2_UP_BUTTON)-1u)&~3u
};

static int rear_shortcut_context(void)
{
    u32 menu=Z72_DISPLAY_BYTE(0xb1824f0cu),playback=Z72_DISPLAY_BYTE(0xb1828174u);
    /* APPLV receives button reports independently of the live display state. */
    return !Z72_DISPLAY_WORD(0xb25519b8u) && !Z72_DISPLAY_BYTE(0xb1821b18u) &&
        Z72_DISPLAY_WORD(0xb202f728u)==0xb1821b1cu && !Z72_DISPLAY_WORD(0xb181dabcu) &&
        !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
}

static int release_mode_page(void)
{
    u32 app=Z72_DISPLAY_BYTE(0xb1821b18u),page=Z72_DISPLAY_BYTE(0xb20327b4u);
    if (Z72_DISPLAY_WORD(0xb25519b8u) || page<0x2e || page>0x30) return 0;
    /* Both the i-menu app and the adjustment app host the C 1.70 release pages. */
    if (app==3 || app==4) return Z72_DISPLAY_WORD(0xb202f728u+4*app)==0xb1821a08u;
    return (app==0x10 || app==0x11) && Z72_DISPLAY_WORD(0xb202f728u+4*app)==0xb1823430u;
}

static u32 route(u32 packet,u32 a,u32 b,u32 c,const struct z72_f2_directions *directions)
{
    static u32 nav_claimed;
    static u32 rear_bindings[2];
    int shooting=packet && z72_f2_photo_context();
    if (!packet) return Z72_INPUT_NATIVE(packet,a,b,c);
    const u32 *source=(const u32 *)packet;
    u32 menu_delete=shooting ? z72_fn_menu_switches(packet) : 0;
    u32 held=(menu_delete&1u) ? DELETE_MASK : 0;
    u32 previous=(menu_delete&2u) ? DELETE_MASK : 0;
    u32 borrowed=z72_fn_borrowed();
    u32 consumed_directions=directions->consumed;
    /* The dial task already received these edges. APPLV reads the stock
     * Fn assignments and could use a borrowed edge to open My Menu. */
    u32 consumed=z72_fn_dial_borrowed(borrowed)|consumed_directions;
    int rear_context=shooting || rear_shortcut_context();
    for (u32 button=0;button<Z72_F2_BUTTONS;++button) {
        int rear=button==Z72_F2_PLAY_BUTTON || button==Z72_F2_RELEASE_BUTTON;
        u32 key=1u<<button;
        if ((borrowed|consumed_directions)&key) continue;
        int down=z72_f2_held(packet,button),was_down=z72_f2_was_held(packet,button);
        if (!down && !was_down) continue;
        if (!was_down) nav_claimed&=~key;
        if (!shooting && !rear) {
            /* Keep a claimed press from the camera through its release. */
            consumed|=nav_claimed&key;
            if (!down) nav_claimed&=~key;
            continue;
        }
        u32 binding=button>=Z72_F2_NATIVE_BUTTONS ? z72_f2_active_target(&z72_fn_action,button) : 0;
        int direct_play=(rear || button>=Z72_F2_UP_BUTTON) && binding==Z72_FN_PLAYBACK+1;
        u32 bit=rear && was_down ? rear_bindings[button-Z72_F2_PLAY_BUTTON] : 0;
        int shortcuts=!rear || rear_context;
        if (rear ? z72_f2_pressed(packet,button) : !binding || direct_play) {
            if (shortcuts && (direct_play || (play_target(button) && z72_f2_active_target(&play_action,button))))
                bit=PLAY_MASK;
            else if ((shortcuts || (button==Z72_F2_PLAY_BUTTON && release_mode_page())) &&
                     release_target(button) && z72_f2_active_target(&release_action,button))
                bit=RELEASE_MASK;
        }
        /* Deliver the matching release even if the press changed the app or display. */
        if (rear) rear_bindings[button-Z72_F2_PLAY_BUTTON]=down ? bit : 0;
        if (!bit && (!shooting || binding)) continue;
        int assigned=bit || (button>=Z72_F2_NATIVE_BUTTONS && z72_f2_has_assignment(button));
        if (button>=Z72_F2_UP_BUTTON) {
            if (assigned && z72_f2_pressed(packet,button)) nav_claimed|=key;
            assigned=!!(nav_claimed&key);
            if (!down) nav_claimed&=~key;
            if (!assigned) continue;
        }
        if (assigned)
            consumed|=key;
        if (down) held|=bit;
        if (was_down) previous|=bit;
    }
    if (!consumed && !menu_delete) return Z72_INPUT_NATIVE(packet,a,b,c);

    /* 1053b44c copies 0x174 input bytes to the APPLV work packet. Run
     * observers on the physical input, then forward a private packet so
     * other native subscribers still see the original switch state. */
    u32 mapped[Z72_FN_PACKET_WORDS];
    for (u32 i=0;i<Z72_FN_PACKET_WORDS;++i) mapped[i]=source[i];
    for (u32 button=0;button<Z72_F2_BUTTONS;++button)
        if (consumed&(1u<<button)) z72_f2_clear_key(mapped,button);
    z72_f2_project_directions(mapped,directions);
    u32 changed_bits=held|previous;
    u32 now=mapped[GROUP]|held;
    u32 before=mapped[GROUP+1]|previous;
    u32 edges=(now^before)&changed_bits;
    mapped[GROUP]=now;
    mapped[GROUP+1]=before;
    mapped[GROUP+2]=(mapped[GROUP+2]&~changed_bits)|edges;
    mapped[GROUP+3]=(mapped[GROUP+3]&~changed_bits)|(edges&now);
    mapped[GROUP+4]=(mapped[GROUP+4]&~changed_bits)|(edges&before);
    return Z72_INPUT_NATIVE((u32)mapped,a,b,c);
}

static void observe(u32 packet)
{
    u32 borrowed=z72_fn_borrowed();
    if (!packet || !borrowed) {
        z72_features_observe_input(packet);
        return;
    }
    const u32 *source=(const u32 *)packet;
    u32 physical[Z72_FN_PACKET_WORDS];
    for (u32 i=0;i<Z72_FN_PACKET_WORDS;++i) physical[i]=source[i];
    for (u32 bits=borrowed;bits;bits&=bits-1) z72_f2_clear_key(physical,__builtin_ctz(bits));
    z72_features_observe_input((u32)physical);
}

static struct z72_f2_extra_controls controls={
    .factory_icon={PLAY_ICON,RELEASE_ICON,DELETE_ICON,UP_ICON,DOWN_ICON,LEFT_ICON,RIGHT_ICON,OK_ICON},
    .rear_cover={0,212,84,24,26},
    .rear_highlight={
        {0,37,90,16,16},{0,230,204,16,16},{0,55,90,16,16},
        {0,224,155,8,8},{0,224,177,8,8},{0,213,166,8,8},{0,235,166,8,8},{0,224,166,8,8}
    },
    .stock=&z72_fn_menu,.legacy_playback=&play_action,.route=route,.observe=observe
};

static const unsigned short *label(u32 language,u32 offset)
{
    if (offset==OVERFLOW_LABEL) return u"--";
    static const unsigned short *const labels[][DIAL_LABEL+1]={
        {u"Playback button",u"Release mode button",u"Delete button",
         u"Up button",u"Down button",u"Left button",u"Right button",u"OK button",
         u"Default function",u"Hold + turn command dials"},
        {u"播放按钮",u"释放模式按钮",u"删除按钮",
         u"方向按钮（上）",u"方向按钮（下）",u"方向按钮（左）",u"方向按钮（右）",u"OK 按钮",
         u"原厂功能",u"按住转拨盘"},
        {u"重播按鍵",u"快門釋放模式按鍵",u"刪除按鍵",
         u"方向按鍵（上）",u"方向按鍵（下）",u"方向按鍵（左）",u"方向按鍵（右）",u"OK 按鍵",
         u"原廠功能",u"按住轉指令撥盤"}
    };
    return labels[language][offset];
}

static void bind(u32 first,u32 icon)
{
    for (u32 i=0;i<Z72_F2_EXTRA_BUTTONS;++i) {
        controls.title[i]=first+i;
        controls.rear_highlight[i].icon=icon+(i<Z72_F2_LEGACY_EXTRA_BUTTONS ? i : NAV_HIGHLIGHT_IMAGE);
        controls.button_icon[i]=controls.factory_icon[i];
    }
    controls.rear_cover.icon=icon+REAR_COVER_IMAGE;
    controls.button_icon[1]=icon+RELEASE_BUTTON_IMAGE;
    controls.factory_label=first+FACTORY_LABEL;
    controls.dial_label=first+DIAL_LABEL;
    controls.overflow_label=first+OVERFLOW_LABEL;
    z72_f2_extend(&controls);
}

static const struct z72_icon_resource images[]={
    {0,sizeof(play_highlight),{0,0},play_highlight},
    {0,sizeof(release_highlight),{0,0},release_highlight},
    {0,sizeof(delete_highlight),{0,0},delete_highlight},
    {0,sizeof(rear_af_on_cover),{0,0},rear_af_on_cover},
    {0x100,sizeof(release_button_icon),{0,0},release_button_icon},
    {0,sizeof(nav_highlight),{0,0},nav_highlight}
};

/* The native CJK faces lack 厂 and 廠. Keep the stock outlines for 原功能. */
static const struct z72_menu_glyph factory_glyphs[]={
    {0x0000,207,0x109f3a34u},
    {0x529f,246,0x10a045fdu},
    {0x5382,sizeof(menu_u5382),(u32)menu_u5382},
    {0x539f,273,0x10a274ccu},
    {0x5ee0,sizeof(menu_u5ee0),(u32)menu_u5ee0},
    {0x80fd,459,0x10a12eecu}
};
static const unsigned short factory_font_labels[]={FACTORY_LABEL};
static const struct z72_menu_font factory_font={
    factory_glyphs,sizeof(factory_glyphs)/sizeof(*factory_glyphs),factory_font_labels,1
};
static const struct z72_menu_resources resources={
    .labels=OVERFLOW_LABEL+1,.label=label,.icons=sizeof(images)/sizeof(*images),.images=images,
    .bind=bind,.menu_font=&factory_font
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_f2_controls={
    .resources=&resources,.f2=&play_action,.load_settings=load,.update_live=z72_fn_update
};
