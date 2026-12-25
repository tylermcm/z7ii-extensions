/* SPDX-License-Identifier: MIT */
#include "teleconverter.h"
#include "host_version.h"
#include "photo_menu.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

static u32 choice,buttons[TELE_ROLES],pending;

static struct extension_settings_file button_config=Z72_EXTENSION_SETTINGS("TELEKEYS",0x314b5444u,0);
static int valid_buttons(const u32 *words,u32 count)
{
    if (count!=TELE_ROLES) return 0;
    for (u32 role=0;role<TELE_ROLES;++role)
        if (words[role]>>Z72_F2_BUTTONS) return 0;
    return 1;
}

/* Settings are applied before load_settings, and the menu asks on every
 * redraw. The check hashes the host code, so do it once. */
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
    u32 words[TELE_ROLES]={0};
    if (extension_settings_load_record(&button_config,words,TELE_ROLES,valid_buttons)!=TELE_ROLES) return;
    for (u32 i=0;i<TELE_ROLES;++i) __atomic_store_n(&buttons[i],words[i],__ATOMIC_RELEASE);
}

/* Input task: note press edges only. Holding a button does nothing more. */
void tele_input(u32 packet)
{
    const u32 assigned=bound(TELE_TOGGLE_1_4)|bound(TELE_TOGGLE_2_0)|bound(TELE_STEP);
    if (!assigned || !packet || !z72_f2_photo_context()) return;
    u32 pressed=0;
    for (u32 bits=assigned;bits;bits&=bits-1u) {
        const u32 button=__builtin_ctz(bits);
        if (z72_f2_pressed(packet,button)) pressed|=1u<<button;
    }
    if (pressed) __atomic_fetch_or(&pending,pressed,__ATOMIC_RELEASE);
}

/* Pressing the key of the active factor turns it off. The other key switches
 * straight to its own factor. */
static u32 after_press(u32 current,u32 role)
{
    if (role==TELE_STEP) return current+1u<TELE_CHOICES ? current+1u : TELE_OFF;
    const u32 factor=role==TELE_TOGGLE_1_4 ? TELE_1_4 : TELE_2_0;
    return current==factor ? TELE_OFF : factor;
}

/* GUI task. A busy screen delays the press; leaving live view drops it. The
 * factor set by a button lasts until power-off. The menu choice is the one
 * restored at the next power-on, so a press never has to wait for the card. */
void tele_update(void)
{
    if (!__atomic_load_n(&pending,__ATOMIC_ACQUIRE)) return;
    if (!z72_f2_photo_context()) {
        __atomic_store_n(&pending,0,__ATOMIC_RELEASE);
        return;
    }
    if (CALL(0x106355a1u,u32,void)()) return;
    const u32 pressed=__atomic_exchange_n(&pending,0,__ATOMIC_ACQ_REL);
    for (u32 role=0;role<TELE_ROLES;++role)
        for (u32 bits=pressed&bound(role);bits;bits&=bits-1u) {
            if (!z72_f2_active_target(&tele_actions[role],__builtin_ctz(bits))) continue;
            tele_apply(after_press(tele_choice(),role));
            z72_photo_menu_refresh_status(&tele_menu);
            return;
        }
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_digital_teleconverter={
    .setup=&tele_menu,.resources=&tele_resources,.settings_profiles=tele_profiles,.f2=tele_actions,
    .load_settings=tele_load,.observe_input=tele_input,.update_live=tele_update
};
