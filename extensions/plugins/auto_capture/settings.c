/* SPDX-License-Identifier: MIT */
#include "auto_capture.h"
#include "extension_settings.h"
/* Emulator previews build with another first-run value; the camera uses AC_DEFAULT. */
#ifndef Z72_AUTO_CAPTURE_DEFAULT
#define Z72_AUTO_CAPTURE_DEFAULT AC_DEFAULT
#endif
static z72_u32 settings=Z72_AUTO_CAPTURE_DEFAULT;
static int valid(z72_u32 value) { return ac_settings_valid(value); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AUTOCAP",0x31504341u,valid);

void auto_load(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&settings,value<0 ? Z72_AUTO_CAPTURE_DEFAULT : (z72_u32)value,__ATOMIC_RELEASE);
}

z72_u32 auto_options(void) { return __atomic_load_n(&settings,__ATOMIC_ACQUIRE); }

int auto_save(z72_u32 value)
{
    if (!ac_settings_valid(value)) return 0;
    if (value==auto_options()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&settings,value,__ATOMIC_RELEASE);
    if (!ac_has_criteria(value)) auto_disarm(AUTO_DISARM_SETTINGS);
    return 1;
}
