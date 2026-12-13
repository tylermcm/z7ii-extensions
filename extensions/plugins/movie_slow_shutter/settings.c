/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"
#include "slow_shutter.h"

static z72_u32 cfg_load,cfg_save;

static int valid(z72_u32 value)
{
    return value<=1u;
}

static struct extension_settings_file settings=
    Z72_EXTENSION_SETTINGS("SLOWDEV",0x31574c53u,valid);

int z72_slow_shutter_save_settings(z72_u32 value)
{
    const int saved=extension_settings_save(&settings,value);
    __atomic_store_n(&cfg_save,saved ? 2u : 1u,__ATOMIC_RELAXED);
    return saved;
}

static int restore(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    if (words[0]!=z72_slow_shutter_enabled() && !z72_slow_shutter_set(words[0],0)) return 0;
    __atomic_store_n(&cfg_load,words[0]+1u,__ATOMIC_RELAXED);
    return 1;
}

static const z72_u32 defaults[]={0};
const struct extension_settings_profile z72_slow_shutter_profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

void z72_slow_shutter_collect_settings(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"cfg_load",__atomic_load_n(&cfg_load,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"cfg_save",__atomic_load_n(&cfg_save,__ATOMIC_RELAXED));
}
