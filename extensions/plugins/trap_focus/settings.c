/* SPDX-License-Identifier: MIT */
#include "trap.h"
static z72_u32 settings=TRAP_DEFAULT;
static int valid(z72_u32 value) { return (value>>TRAP_SHOTS_SHIFT)<TRAP_SHOT_OPTIONS; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("TRAPDEV",0x31505254u,valid);

static void apply(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    __atomic_store_n(&settings,words[0],__ATOMIC_RELEASE);
}

static const z72_u32 defaults[]={TRAP_DEFAULT};
const struct extension_settings_profile trap_settings_profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

z72_u32 trap_options(void) { return __atomic_load_n(&settings,__ATOMIC_ACQUIRE); }

int trap_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=trap_options(); return 1; }
    if (phase==Z72_RESET_APPLY) return trap_options()==TRAP_DEFAULT || trap_save(TRAP_DEFAULT);
    if (!extension_settings_save(&config,state[0])) return 0;
    __atomic_store_n(&settings,state[0],__ATOMIC_RELEASE);
    return 1;
}

int trap_save(z72_u32 value)
{
    if ((value&TRAP_ENABLED) && !trap_available()) return 0;
    return extension_settings_save(&config,value);
}
