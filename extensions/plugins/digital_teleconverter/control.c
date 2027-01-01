/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "teleconverter.h"
#include "live_zoom.h"
#include "host_version.h"
#include "photo_menu.h"
#include "photo_crop.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

static u32 choice,buttons[TELE_ROLES];
/* Presses in order, oldest in the low four bits, as button+1. */
static u32 pending;
enum { PRESS_BITS=4, PRESS_MASK=(1u<<PRESS_BITS)-1u };
_Static_assert(Z72_F2_BUTTONS<PRESS_MASK,"Button number does not fit a queued press");

static struct extension_settings_file button_config=Z72_EXTENSION_SETTINGS("TELEKEYS",0x314b5444u,0);
static int valid_buttons(const u32 *words,u32 count)
{
    if (count!=TELE_ROLES) return 0;
    for (u32 role=0;role<TELE_ROLES;++role)
        if (words[role]>>Z72_F2_BUTTONS) return 0;
    return 1;
}

/* The menu asks on every redraw. The check hashes the host code, so do it once. */
int tele_supported(void)
{
    static u32 checked;
    if (!checked) checked=z72_host_detect()==Z72_HOST_R5 ? 1u : 2u;
    return checked==1u;
}

u32 tele_choice(void) { return __atomic_load_n(&choice,__ATOMIC_ACQUIRE); }

void tele_apply(u32 value)
{
    static const unsigned char areas[TELE_CHOICES]={
        [TELE_OFF]=Z72_VIEW_ORIGINAL, [TELE_1_4]=Z72_VIEW_TELE_1_4, [TELE_2_0]=Z72_VIEW_TELE_2_0
    };
    if (value>=TELE_CHOICES || !tele_supported()) value=TELE_OFF;
    __atomic_store_n(&choice,value,__ATOMIC_RELEASE);
    z72_xpan_set_teleconverter(areas[value]);
}

static u32 bound(u32 role) { return __atomic_load_n(&buttons[role],__ATOMIC_ACQUIRE); }

u32 tele_button(u32 role,u32 button)
{
    return button<Z72_F2_BUTTONS && (bound(role)&(1u<<button));
}

int tele_save_button(u32 role,u32 button,u32 assigned)
{
    if (button>=Z72_F2_BUTTONS || (assigned && !tele_supported())) return 0;
    u32 words[TELE_ROLES];
    for (u32 i=0;i<TELE_ROLES;++i) words[i]=bound(i);
    const u32 next=assigned ? words[role]|(1u<<button) : words[role]&~(1u<<button);
    if (next==words[role]) return 1;
    words[role]=next;
    if (!extension_settings_save_record(&button_config,words,TELE_ROLES,valid_buttons)) return 0;
    __atomic_store_n(&buttons[role],next,__ATOMIC_RELEASE);
    return 1;
}

void tele_load(void)
{
    tele_last_load();
    u32 words[TELE_ROLES]={0};
    if (extension_settings_load_record(&button_config,words,TELE_ROLES,valid_buttons)!=TELE_ROLES) return;
    for (u32 i=0;i<TELE_ROLES;++i) __atomic_store_n(&buttons[i],words[i],__ATOMIC_RELEASE);
}

/* The input task adds presses while the GUI task may take all of them. */
static void queue_press(u32 button)
{
    u32 old=__atomic_load_n(&pending,__ATOMIC_ACQUIRE),next;
    do {
        u32 shift=0;
        while (shift<32u && (old>>shift)&PRESS_MASK) shift+=PRESS_BITS;
        if (shift>=32u) return;
        next=old|((button+1u)<<shift);
    } while (!__atomic_compare_exchange_n(&pending,&old,next,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
}

/* Input task: note press edges only. Holding a button does nothing more.
 * Leaving live view drops presses the screen has not caught up with. */
void tele_input(u32 packet)
{
    if (!z72_f2_photo_context()) {
        __atomic_store_n(&pending,0,__ATOMIC_RELEASE);
        return;
    }
    if (!packet) return;
    for (u32 bits=bound(TELE_TOGGLE_1_4)|bound(TELE_TOGGLE_2_0)|bound(TELE_STEP);bits;bits&=bits-1u) {
        const u32 button=__builtin_ctz(bits);
        if (z72_f2_pressed(packet,button)) queue_press(button);
    }
}

/* Pressing the key of the active factor turns it off. The other key switches
 * straight to its own factor. */
static u32 after_press(u32 current,u32 role)
{
    if (role==TELE_STEP) return current+1u<TELE_CHOICES ? current+1u : TELE_OFF;
    const u32 factor=role==TELE_TOGGLE_1_4 ? TELE_1_4 : TELE_2_0;
    return current==factor ? TELE_OFF : factor;
}

static u32 role_of(u32 button)
{
    u32 role=0;
    while (role<TELE_ROLES && !z72_f2_active_target(&tele_actions[role],button)) ++role;
    return role;
}

/* GUI task. A busy screen delays presses without losing any. A press itself
 * never writes the card, last_factor.c does that a moment later. */
void tele_update(void)
{
    if (!__atomic_load_n(&pending,__ATOMIC_ACQUIRE)) return;
    if (!z72_f2_photo_context()) {
        __atomic_store_n(&pending,0,__ATOMIC_RELEASE);
        return;
    }
    if (CALL(0x106355a1u,u32,void)()) return;
    const u32 before=tele_choice();
    u32 next=before;
    for (u32 presses=__atomic_exchange_n(&pending,0,__ATOMIC_ACQ_REL);presses;presses>>=PRESS_BITS) {
        const u32 role=role_of((presses&PRESS_MASK)-1u);
        if (role<TELE_ROLES) next=after_press(next,role);
    }
    if (next==before) return;
    tele_apply(next);
    tele_last_pressed(next);
    z72_photo_menu_refresh_status(&tele_menu);
}

static void after_pass(void)
{
    tele_zoom_update();
    tele_last_update();
}

static void register_services(struct z72_services *services)
{
    services->zoom_boxes=tele_zoom_boxes;
    services->zoom_crop=tele_zoom_crop;
    services->zoom_cropped=tele_zoom_cropped;
    services->zoom_running=tele_zoom_running;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_digital_teleconverter={
    .register_services=register_services,
    .setup=&tele_menu,.resources=&tele_resources,.settings_profiles=tele_profiles,.f2=tele_actions,
    .photo_status_left_icon=tele_status_icon,
    .load_settings=tele_load,.observe_input=tele_input,.update_live=tele_update,
    .after_live=after_pass,.after_live_idle=after_pass,
    .before_display_packet=tele_zoom_before,.after_secondary_packet=tele_zoom_after
};
