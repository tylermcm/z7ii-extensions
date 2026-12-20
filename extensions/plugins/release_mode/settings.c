/* SPDX-License-Identifier: MIT */
#include "display_state.h"
#include "extension_settings.h"
#include "features.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;

enum { UNSAVED, SINGLE, CONTINUOUS_L, CONTINUOUS_H, CONTINUOUS_EXTENDED, SELF_TIMER };
enum { NATIVE_SINGLE, NATIVE_CONTINUOUS, NATIVE_TIMER=4 };

static int valid(u32 mode)
{
    return mode<=SELF_TIMER;
}

static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("RELEASE",0x314c4552u,valid);

static u32 current_mode(void)
{
    if (z72_photo_property(Z72_PHOTO_SELF_TIMER)==1) return SELF_TIMER;
    u32 mode=z72_photo_property(Z72_PHOTO_RELEASE_MODE);
    if (mode==NATIVE_SINGLE) return SINGLE;
    if (mode==NATIVE_TIMER) return SELF_TIMER;
    if (mode!=NATIVE_CONTINUOUS) return UNSAVED;

    u32 speed=z72_photo_property(Z72_PHOTO_CONTINUOUS_MODE);
    return speed<=2 ? CONTINUOUS_L+speed : UNSAVED;
}

static int snapshot(u32 *words,u32 count)
{
    (void)count;
    /* Save confirmation runs in the setup menu, outside live capture idle. */
    if (z72_photo_powering_off()) return 0;
    words[0]=current_mode();
    return words[0]!=UNSAVED;
}

static int set_property(u32 property,u32 value)
{
    return z72_photo_property(property)==value || z72_photo_set_property(property,value);
}

static int restore(const u32 *words,u32 count)
{
    (void)count;
    u32 mode=words[0];
    if (mode==UNSAVED) return 1;
    if (!z72_active_photo_output() || z72_photo_powering_off()) return 0;
    if (current_mode()==mode) return 1;

    u32 (*pressed)(u32)=(u32 (*)(u32))0x1022cfa7u;
    if (!z72_photo_capture_idle() || z72_photo_capture_owned(0) ||
        pressed(0x58) || pressed(0x59)) return 0;

    /* Stock release menu at 0x10603cd6: select the timer on its own, or
     * clear it, select S/continuous, then select the continuous speed. */
    if (!set_property(Z72_PHOTO_SELF_TIMER,mode==SELF_TIMER)) return 0;
    if (mode==SELF_TIMER) return current_mode()==mode;
    if (!set_property(Z72_PHOTO_RELEASE_MODE,mode==SINGLE ? NATIVE_SINGLE : NATIVE_CONTINUOUS)) return 0;
    if (mode!=SINGLE && !set_property(Z72_PHOTO_CONTINUOUS_MODE,mode-CONTINUOUS_L)) return 0;
    return current_mode()==mode;
}

static const u32 defaults[]={UNSAVED};
static const struct extension_settings_profile profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.restore=restore,.snapshot=snapshot,
     .user_slot_selection_mask=~0u}, /* Unsaved U slots leave the native mode alone. */
    {0},
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_release_mode={
    .settings_profiles=profiles,
};
