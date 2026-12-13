/* SPDX-License-Identifier: MIT */
#include "raw.h"

static int valid(z72_u32 value)
{
    return !(value&0x2au) && ((value>>6)&3u)<=2u && ((value>>8)&255u)<=4u &&
           ((value>>16)&255u)<=2u && ((value&~RAW_CFG_SYNC_OFF)>>24)<=2u;
}

static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("RAWDEV",0x31574152u,valid);

int raw_save_options(z72_u32 options)
{
    return extension_settings_save(&settings,options);
}

static int restore(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    return raw_apply_options(words[0],0);
}

static const z72_u32 defaults[]={RAW_DEFAULT_OPTIONS};
const struct extension_settings_profile raw_settings_profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.restore=restore},
    {0},
};
