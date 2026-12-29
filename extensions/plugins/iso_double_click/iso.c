/* SPDX-License-Identifier: MIT */
#include "iso.h"
#include "extension_settings.h"

#define ISO_WORD(a) (*(volatile z72_u32 *)(a))
#define ISO_BYTE(a) (*(volatile unsigned char *)(a))
#define ISO_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { ISO_IDLE, ISO_FIRST_DOWN, ISO_FIRST_UP, ISO_SECOND_DOWN };
enum { ISO_PHOTO=1, ISO_MOVIE=2, ISO_CLICK_MS=350, ISO_BUTTON=0x20000000u };

/* The input callback owns the gesture. The GUI task consumes the request. */
static z72_u32 iso_phase, iso_gesture_context, iso_started;
static volatile z72_u32 iso_request, iso_shortcut_enabled;

static z72_u32 iso_now(void) { return ISO_CALL(0x1062e59du,z72_u32,void)(); }

static z72_u32 iso_context(void)
{
    z72_u32 output=ISO_WORD(0xb181d3a4u)&7u, scene=ISO_BYTE(0xb181da91u);
    z72_u32 menu=ISO_BYTE(0xb1824f0cu), playback=ISO_BYTE(0xb1828174u);
    z72_u32 shooting=ISO_WORD(0xb25519b8u);
    /* The stock ISO overlay can persist between taps and during the release. */
    z72_u32 adjustment=ISO_BYTE(0xb202be70u);
    if (!((output==1 && scene==0) || (output==4 && scene==2)) ||
        ISO_BYTE(0xb1821b18u) || ISO_WORD(0xb202f728u)!=0xb1821b1cu ||
        (adjustment && adjustment!=5) || ISO_WORD(0xb181dabcu) ||
        ISO_BYTE(0xb202c016u) || ISO_BYTE(0xb202c017u) ||
        (menu>=1 && menu<=3) || (playback>=1 && playback<=3) || shooting>1) return 0;
    return shooting ? ISO_MOVIE : ISO_PHOTO;
}

static void iso_double_click_input(z72_u32 packet)
{
    if (!__atomic_load_n(&iso_shortcut_enabled,__ATOMIC_ACQUIRE)) {
        iso_phase=ISO_IDLE;
        return;
    }
    if (!packet) return;
    /* SW1 group +0x0c and +0x10 are the debounced press and release masks. */
    z72_u32 down=ISO_WORD(packet+0x24u)&ISO_BUTTON;
    z72_u32 up=ISO_WORD(packet+0x28u)&ISO_BUTTON;
    if (!down && !up && !iso_phase) return;
    z72_u32 context=iso_context();
    if (!context || (ISO_WORD(packet+0x54u)|ISO_WORD(packet+0x58u)|
                     ISO_WORD(packet+0x5cu)|ISO_WORD(packet+0x60u))) {
        iso_phase=ISO_IDLE;
        return;
    }
    if (!down && !up) return;

    z72_u32 now=iso_now();
    if (context!=iso_gesture_context || now-iso_started>ISO_CLICK_MS) iso_phase=ISO_IDLE;
    if (down) {
        if (iso_phase==ISO_FIRST_UP) {
            iso_started=now;
            iso_phase=ISO_SECOND_DOWN;
        } else if (iso_phase==ISO_IDLE) {
            iso_gesture_context=context;
            iso_started=now;
            iso_phase=ISO_FIRST_DOWN;
        }
    } else if (iso_phase==ISO_FIRST_DOWN) iso_phase=ISO_FIRST_UP;
    else if (iso_phase==ISO_SECOND_DOWN) {
        iso_phase=ISO_IDLE;
        /* Publish the capture context and time together to expire stale requests. */
        __atomic_store_n(&iso_request,(now<<2)|context,__ATOMIC_RELEASE);
    }
}

static void iso_double_click_update(void)
{
    if (!__atomic_load_n(&iso_request,__ATOMIC_ACQUIRE)) return;
    z72_u32 request=__atomic_exchange_n(&iso_request,0,__ATOMIC_ACQ_REL);
    if (!__atomic_load_n(&iso_shortcut_enabled,__ATOMIC_ACQUIRE)) return;
    z72_u32 context=iso_context();
    if (!context || (request&3u)!=context) return;
    if (((iso_now()-(request>>2))&0x3fffffffu)>ISO_CLICK_MS) return;

    z72_u32 (*get)(z72_u32)=ISO_CALL(0x1063c7d5u,z72_u32,z72_u32);
    /* The native dial uses the photo Auto ISO property or its movie M counterpart. */
    z72_u32 movie=context==ISO_MOVIE;
    if ((movie && get(0x1623u)!=0x20u) ||
        ISO_CALL(0x10580591u,z72_u32,z72_u32,z72_u32)(movie ? 0x113u : 0x1bu,0)) return;
    z72_u32 property=movie ? 0xc07u : 0x508u;
    z72_u32 automatic=get(property);
    if (automatic<=1u)
        ISO_CALL(0x1063c7e1u,z72_u32,z72_u32,z72_u32)(property,automatic^1u);
}

static int iso_setting_valid(z72_u32 value)
{
    return value<=1u;
}

static struct extension_settings_file iso_settings_file=
    Z72_EXTENSION_SETTINGS("ISO",0x314f5349u,iso_setting_valid); /* ISO1 */

z72_u32 iso_enabled(void)
{
    return __atomic_load_n(&iso_shortcut_enabled,__ATOMIC_ACQUIRE);
}

static void apply_enabled(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    __atomic_store_n(&iso_request,0,__ATOMIC_RELEASE);
    __atomic_store_n(&iso_shortcut_enabled,words[0],__ATOMIC_RELEASE);
}

static const z72_u32 defaults[]={0};
static const struct extension_settings_profile iso_settings_profiles[]={
    {.file=&iso_settings_file,.defaults=defaults,.count=1,.apply=apply_enabled},
    {0},
};

int iso_set_enabled(z72_u32 enabled) { return extension_settings_save(&iso_settings_file,enabled); }

__attribute__((visibility("hidden"))) const struct z72_feature z72_iso_double_click={
    .observe_input=iso_double_click_input,
    .update_live=iso_double_click_update,
    .setup=&iso_setup,
    .settings_profiles=iso_settings_profiles,
    .reset_custom=iso_reset_custom,
};
