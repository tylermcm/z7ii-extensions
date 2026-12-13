/* SPDX-License-Identifier: MIT */
#include "settings.h"

static z72_u32 raised;
static int valid_profile(z72_u32 value) { return value<=1; }
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("BITRATE",0x31414256u,valid_profile);

static void apply(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    __atomic_store_n(&raised,words[0],__ATOMIC_RELEASE);
}

static const z72_u32 defaults[]={0};
const struct extension_settings_profile z72_bitrate_profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

z72_u32 z72_bitrate_profile(void)
{
    return __atomic_load_n(&raised,__ATOMIC_ACQUIRE);
}

int z72_bitrate_save_profile(z72_u32 profile)
{
    return extension_settings_save(&settings,profile);
}

char z72_bitrate_settings_drive(void)
{
    return extension_settings_module_drive();
}
