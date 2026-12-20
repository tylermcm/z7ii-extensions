/* SPDX-License-Identifier: MIT */
#include "shortcut.h"
#include "extension_settings.h"

static z72_u32 assignments,extra_assignments[2];
enum { EXTRA_BIT=4*Z72_F2_NATIVE_BUTTONS };
static int valid(z72_u32 word)
{
    /* Keep the original nibbles in place so existing button assignments load unchanged. */
    return (word>>(EXTRA_BIT+Z72_F2_NATIVE_BUTTONS))==0;
}
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFAREA",0x31414641u,valid);
static int extra_valid(z72_u32 word) { return word<1u<<(5*Z72_F2_LEGACY_EXTRA_BUTTONS); }
static int nav_valid(z72_u32 word) { return word<1u<<(5*Z72_F2_NAV_BUTTONS); }
static struct extension_settings_file extra_configs[]={
    Z72_EXTENSION_SETTINGS("AFKEYS",0x314b4641u,extra_valid),
    Z72_EXTENSION_SETTINGS("AFNAV",0x314e4641u,nav_valid)
};

void af_shortcut_load(void)
{
    int word=extension_settings_select(&config);
    __atomic_store_n(&assignments,word<0 ? 0u : (z72_u32)word,__ATOMIC_RELEASE);
    for (unsigned slot=0;slot<2;++slot) {
        word=extension_settings_select(&extra_configs[slot]);
        __atomic_store_n(&extra_assignments[slot],word<0 ? 0u : (z72_u32)word,__ATOMIC_RELEASE);
    }
}

z72_u32 af_shortcut_target(z72_u32 button)
{
    if (button>=Z72_F2_BUTTONS) return 0;
    if (button>=Z72_F2_NATIVE_BUTTONS) {
        unsigned slot=button>=Z72_F2_UP_BUTTON;
        unsigned shift=5*(button-(slot ? Z72_F2_UP_BUTTON : Z72_F2_NATIVE_BUTTONS));
        z72_u32 word=__atomic_load_n(&extra_assignments[slot],__ATOMIC_ACQUIRE);
        z72_u32 target=(word>>shift)&31u;
        return z72_photo_af_name(target) ? target : 0;
    }
    z72_u32 word=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    z72_u32 target=((word>>(4*button))&15u)|(((word>>(EXTRA_BIT+button))&1u)<<4);
    return z72_photo_af_name(target) ? target : 0;
}

int af_shortcut_save(z72_u32 button,z72_u32 target)
{
    if (button>=Z72_F2_BUTTONS || (target && !z72_photo_af_name(target))) return 0;
    if (button>=Z72_F2_NATIVE_BUTTONS) {
        unsigned slot=button>=Z72_F2_UP_BUTTON;
        unsigned shift=5*(button-(slot ? Z72_F2_UP_BUTTON : Z72_F2_NATIVE_BUTTONS));
        z72_u32 previous=__atomic_load_n(&extra_assignments[slot],__ATOMIC_ACQUIRE);
        z72_u32 updated=(previous&~(31u<<shift))|(target<<shift);
        if (previous==updated) return 1;
        if (!extension_settings_save(&extra_configs[slot],updated)) return 0;
        __atomic_store_n(&extra_assignments[slot],updated,__ATOMIC_RELEASE);
        return 1;
    }
    unsigned shift=4*button;
    unsigned high=EXTRA_BIT+button;
    z72_u32 previous=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    z72_u32 updated=(previous&~((15u<<shift)|(1u<<high)))|((target&15u)<<shift)|((target>>4)<<high);
    if (previous==updated) return 1;
    if (!extension_settings_save(&config,updated)) return 0;
    __atomic_store_n(&assignments,updated,__ATOMIC_RELEASE);
    return 1;
}
