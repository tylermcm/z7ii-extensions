/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "tracking.h"
#include "extension_settings.h"
#include "display_state.h"
#include "icon.h"
typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum {
    TRACK_STATE=0x1061dcbfu, TRACK_ENTER=0x10633291u, TRACK_EXIT=0x10553eedu,
    TRACK_CANCEL=0x106332ffu, TRACK_OK_KEY=0x1b, TRACK_EXIT_KEY=0x19,
    TRACK_HINT_WIDGET=30, TRACK_HINT_DESCRIPTOR=0xb181f81cu, TRACK_HINT_CONTROL=0xb181f72cu
};
static int valid(u32 value) { return value<=3; }
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("TRACKDEV",0x314b5254u,valid);
static u32 stored,resume_pending,owned_reticle,poll_after,active_bank;
static u32 session;

static u32 is_selected(void) { return __atomic_load_n(&session,__ATOMIC_ACQUIRE)&1u; }

/* Only the GUI reads active_bank. Publish its value together with the
 * generation and armed flag so the worker never combines two sessions. */
static void set_selected(int value)
{
    u32 token=__atomic_load_n(&session,__ATOMIC_RELAXED);
    if ((token&1u)==(u32)value) return;
    token=((token&~3u)+4u)|(active_bank<<1)|(u32)value;
    __atomic_store_n(&session,token,__ATOMIC_RELEASE);
}

/* C 1.70 widget 30 draws the tracking key legends. Its descriptor has three
 * banks of LCD / external / EVF page masks. Only the GUI callback owns this
 * override. Let the native layout remove and recreate its own text objects. */
static void hide_tracking_hints(int hide)
{
    static const unsigned char offset[]={4,12,16,24,28,36};
    static u32 saved[sizeof(offset)];
    static int hidden;
    if (hide==hidden) return;
    for (u32 i=0;i<sizeof(offset);i++) {
        volatile u32 *mask=(volatile u32 *)(TRACK_HINT_DESCRIPTOR+offset[i]);
        if (hide) { saved[i]=*mask; *mask=0; }
        else *mask=saved[i];
    }
    hidden=hide;
    CALL(0x10554cf9u,void,void)(); /* Invalidate the native display snapshot. */
}

static int remember(u32 bank,u32 enabled)
{
    u32 value=(stored&~(1u<<bank))|(enabled<<bank);
    if (stored==value) return 1;
    if (!extension_settings_save(&cfg,value)) return 0;
    stored=value;
    return 1;
}

static int available(u32 bank)
{
    return z72_af_continuous(bank,z72_af_focus(bank));
}
static int backed(u32 bank) { return z72_af_area(bank)==Z72_SUBJECT_AF_AUTO; }
static int active(u32 bank) { return is_selected() && active_bank==bank && available(bank) && backed(bank); }
static u32 backing_row(u32 bank)
{
    u32 subtype=z72_af_subject(bank,Z72_SUBJECT_AF_AUTO);
    return subtype==1 || subtype==2 ? 7u+subtype : 7u;
}

static int tracking_live(u32 bank)
{
    u32 output=WORD(0xb181d3a4u)&7u,scene=BYTE(0xb181da91u);
    return ((output==1 && !scene) || (output==4 && scene==2)) && z72_focus_live_view(bank);
}

u32 subject_tracking_live_session(void)
{
    u32 token=__atomic_load_n(&session,__ATOMIC_ACQUIRE);
    if (!(token&1u)) return 0;
    u32 bank=(token>>1)&1u;
    if (bank!=z72_af_bank() || !tracking_live(bank) || !available(bank) || !backed(bank)) return 0;
    return token==__atomic_load_n(&session,__ATOMIC_ACQUIRE) ? token : 0;
}

static void disarm(int exit_reticle)
{
    u32 was_selected=is_selected(),owned=owned_reticle;
    set_selected(0);
    owned_reticle=poll_after=0;
    hide_tracking_hints(0);
    if (exit_reticle && was_selected && active_bank==z72_af_bank()) {
        if (backed(active_bank)) CALL(TRACK_EXIT,u32,u32)(TRACK_EXIT_KEY);
        else if (owned) CALL(TRACK_CANCEL,u32,void)();
    }
}

static int restore(const u32 *words,u32 count)
{
    (void)count;
    disarm(1);
    stored=resume_pending=words[0];
    return 1;
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&cfg,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=3u},
    {0},
};

static int leave(u32 bank)
{
    if (!remember(bank,0)) return 0;
    resume_pending&=~(1u<<bank);
    if (active_bank==bank) disarm(1);
    return 1;
}

static void arm(u32 bank)
{
    if (is_selected() && active_bank!=bank) {
        resume_pending|=1u<<active_bank;
        disarm(0);
    }
    if (!is_selected()) poll_after=0;
    resume_pending&=~(1u<<bank);
    active_bank=bank;
    set_selected(1);
}

static int select_tracking(u32 bank)
{
    if (!available(bank) || z72_af_bank()!=bank) return 0;
    u32 prop=z72_af_area_property(bank),old=z72_af_read(prop);
    if (!z72_af_write(prop,Z72_SUBJECT_AF_AUTO) || z72_af_bank()!=bank || !remember(bank,1)) {
        z72_af_write(prop,old);
        return 0;
    }
    arm(bank);
    return 1;
}

static void update(void)
{
    if (!is_selected() && !resume_pending) return;
    u32 bank=z72_af_bank();
    if (is_selected() && active_bank!=bank) {
        /* The selector transition owns the native reticle. */
        resume_pending|=1u<<active_bank;
        disarm(0);
    }
    if (bank==Z72_AF_SWITCHING || !tracking_live(bank)) {
        hide_tracking_hints(0);
        return;
    }
    if (resume_pending&(1u<<bank)) {
        if (!z72_photo_af_live_ready() || !available(bank) || !backed(bank) || z72_photo_af_selected_target()) return;
        arm(bank);
    }
    if (!is_selected()) return;
    if (!available(bank) || !backed(bank)) {
        if (z72_af_bank()!=bank) return;
        disarm(1);
        remember(bank,0);
        return;
    }
    u32 now=CALL(0x1062e59du,u32,void)();
    if ((!poll_after || (int)(now-poll_after)>=0) && !CALL(0x106355a1u,u32,void)()) {
        poll_after=now+100u;
        u32 state=CALL(TRACK_STATE,u32,void)();
        if (state<=1u) {
            const unsigned char source=0; /* Native non-latching first-OK path. */
            owned_reticle=CALL(TRACK_ENTER,u32,const unsigned char *)(&source);
        } else if (state<=3u) owned_reticle=1;
    }
    /* The alternate native "Adjust" presentation also uses this widget. */
    hide_tracking_hints(bank==Z72_AF_PHOTO && owned_reticle && BYTE(0xb202be70u+0x2d2)!=5);
}

static int handle_key(u32 key,u32 *result)
{
    if (key!=TRACK_OK_KEY && key!=TRACK_EXIT_KEY) return 0;
    u32 bank=z72_af_bank();
    if (!active(bank) || !tracking_live(bank)) return 0;
    if (key==TRACK_OK_KEY) {
        if (bank==Z72_AF_MOVIE) return 0; /* Native movie OK latches/releases tracking. */
        *result=0;
        return 1;
    }
    /* W(Q) itself takes the stock exit path after the shared dispatcher returns. */
    disarm(0);
    z72_photo_af_sync_icon();
    remember(bank,0);
    return 0;
}

static int ready(void)
{
    return *(const volatile unsigned short *)(TRACK_STATE-1u)==0xb510u &&
           *(const volatile unsigned short *)(TRACK_ENTER-1u)==0xb57cu &&
           *(const volatile unsigned short *)(TRACK_EXIT-1u)==0xb5f8u &&
           WORD(0x1094aa24u+4*TRACK_HINT_WIDGET)==TRACK_HINT_DESCRIPTOR &&
           WORD(0x10949b30u+4*TRACK_HINT_WIDGET)==0x10525e97u &&
           WORD(TRACK_HINT_DESCRIPTOR+0x2c)==TRACK_HINT_CONTROL && BYTE(TRACK_HINT_DESCRIPTOR+0x28)==5;
}

static struct z72_photo_af_area areas[]={
    {.target=13,.base_row=7,.label=0x7f8u,.available=available,.selected=active,.select=select_tracking,
     .leave=leave,.backing_row=backing_row},
    {0}
};
static const struct z72_icon_resource image={0x100,sizeof(tracking_foreground),{0,0},tracking_foreground};
/* C 1.70 label 0x7f8 already contains the complete localized tracking title. */
static void bind(u32 label,u32 icon) { (void)label; areas[0].icon=icon; }
static const struct z72_menu_resources resources={.icons=1,.images=&image,.bind=bind};
__attribute__((visibility("hidden"))) const struct z72_feature z72_subject_tracking={
    .photo_af=areas,.resources=&resources,.settings_profiles=profiles,.prepare_hooks=ready,
    .update_live=update,.consume_live_key=handle_key
};
