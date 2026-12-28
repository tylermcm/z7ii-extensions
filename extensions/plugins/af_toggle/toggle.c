/* SPDX-License-Identifier: MIT */
#include "extension_settings.h"
#include "f2_menu.h"
#include "af_reticle.h"
#include "photo_af.h"
#include "subject_af.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum {
    MODE_KEYS=(1u<<Z72_F2_BUTTONS)-1u, OLD_CENTER_BIT=1u<<Z72_F2_BUTTONS,
    AF_S=1, AF_C=2
};
static u32 bindings,pending[Z72_F2_BUTTONS];
static int valid(u32 word) { return !(word&~(MODE_KEYS|OLD_CENTER_BIT)); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFTOGGLE",0x31544641u,valid);

static u32 current(void) { return __atomic_load_n(&bindings,__ATOMIC_ACQUIRE); }

static void load(void)
{
    int value=extension_settings_select(&config);
    /* Keep earlier AF-S/C assignments without overriding the camera's f2 choice. */
    __atomic_store_n(&bindings,value<0 ? 0u : (u32)value&MODE_KEYS,__ATOMIC_RELEASE);
}

static int save_mode(u32 button,u32 assigned)
{
    if (button>=Z72_F2_BUTTONS) return 0;
    u32 bit=1u<<button;
    u32 old=current(),next=assigned ? old|bit : old&~bit;
    if (old==next) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    __atomic_store_n(&bindings,next,__ATOMIC_RELEASE);
    return 1;
}

static u32 mode_target(u32 button) { return button<Z72_F2_BUTTONS && (current()&(1u<<button)); }
static struct z72_f2_action mode_action;
static u32 mode_name(u32 value) { (void)value; return mode_action.title; }
static u32 mode_icon(u32 value) { (void)value; return 0xd5u; }
static struct z72_f2_action mode_action={
    .target=mode_target,.save=save_mode,.icon=mode_icon,.name=mode_name
};

static const unsigned short *label(u32 language,u32 offset)
{
    (void)offset;
    static const unsigned short *const labels[]={u"Toggle AF-S/AF-C",u"切换 AF-S/AF-C",u"切換 AF-S/AF-C"};
    return labels[language];
}

static void bind(u32 first,u32 icon)
{
    (void)icon;
    mode_action.title=first;
}

static const struct z72_menu_resources resources={.labels=1,.label=label,.bind=bind};

static void cancel_pending(void)
{
    for (u32 i=0;i<Z72_F2_BUTTONS;++i)
        if (__atomic_load_n(&pending[i],__ATOMIC_RELAXED))
            __atomic_store_n(&pending[i],0,__ATOMIC_RELEASE);
}

static void input(u32 packet)
{
    u32 keys=current()|(1u<<Z72_SUB_SELECTOR_CENTER);
    if (!z72_f2_photo_context()) {
        cancel_pending();
        return;
    }
    for (;keys;keys&=keys-1u) {
        u32 button=__builtin_ctz(keys);
        if (z72_f2_pressed(packet,button)) __atomic_fetch_add(&pending[button],1u,__ATOMIC_RELEASE);
    }
}

static int center_enabled(void)
{
    const struct z72_photo_af_area *tracking=z72_photo_af_extension(Z72_AF_TRACKING);
    return z72_f2_native_assignment(Z72_SUB_SELECTOR_CENTER)==Z72_SELECT_CENTER_POINT &&
        CALL(0x1063c7d5u,u32,u32)(Z72_SUBJECT_AF_AREA)==Z72_SUBJECT_AF_AUTO &&
        z72_subject_af_focus_supported(CALL(0x1063c7d5u,u32,u32)(Z72_SUBJECT_AF_FOCUS)) &&
        !(tracking && tracking->selected());
}

/* The native focus menu checks 43 and writes 56b (106a7a04..106a7a2a).
 * Change properties on the GUI task, never in the raw packet observer. */
static void update(void)
{
    for (u32 i=0;i<Z72_F2_BUTTONS;++i) {
        u32 count=__atomic_load_n(&pending[i],__ATOMIC_RELAXED);
        if (!count) continue;
        if (!z72_f2_photo_context() || z72_photo_af_movie()) {
            cancel_pending();
            return;
        }
        if (CALL(0x106355a1u,u32,void)()) return;
        if (!__atomic_compare_exchange_n(&pending[i],&count,count-1,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)) return;
        if (i==Z72_SUB_SELECTOR_CENTER && center_enabled()) {
            z72_show_or_center_reticle();
            return;
        }
        if (!z72_f2_active_target(&mode_action,i) || CALL(0x10580591u,u32,u32,u32)(0x43,0)) return;
        u32 mode=CALL(0x1063c7d5u,u32,u32)(Z72_SUBJECT_AF_FOCUS);
        if (z72_subject_af_focus_supported(mode))
            CALL(0x1063c7e1u,u32,u32,u32)(Z72_SUBJECT_AF_FOCUS,mode==AF_S ? AF_C : AF_S);
        return;
    }
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_af_toggle={
    .resources=&resources,.f2=&mode_action,.load_settings=load,.observe_input=input,.update_live=update
};
