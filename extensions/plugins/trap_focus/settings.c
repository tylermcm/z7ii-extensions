/* SPDX-License-Identifier: MIT */
#include "trap.h"
#include "extension_settings.h"
static z72_u32 settings=TRAP_DEFAULT;
static int valid(z72_u32 value) { return (value>>TRAP_SHOTS_SHIFT)<TRAP_SHOT_OPTIONS; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("TRAPDEV",0x31505254u,valid);

void trap_load(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&settings,value<0 ? TRAP_DEFAULT : (z72_u32)value,__ATOMIC_RELEASE);
}

z72_u32 trap_options(void) { return __atomic_load_n(&settings,__ATOMIC_ACQUIRE); }

void trap_reset_custom(void) { trap_save(TRAP_DEFAULT); }

int trap_save(z72_u32 value)
{
    if ((value&TRAP_ENABLED) && !trap_available()) return 0;
    if (value==trap_options()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&settings,value,__ATOMIC_RELEASE);
    return 1;
}
