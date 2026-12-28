/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "extension_settings.h"

typedef z72_u32 u32;
/* Old EVDISP records have one bit per mode. A tagged record has one
 * bit per target, including the cases where only the LCD is enabled. */
enum { PER_OUTPUT=1u<<DISP_TARGETS };
static u32 enabled;
static int valid(u32 value)
{
    return value<(1u<<DISP_MODES) || (value>=PER_OUTPUT && value<2*PER_OUTPUT);
}
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("EVDISP",0x31435645u,valid);

int disp_exposure_enabled(enum disp_target target)
{
    return (__atomic_load_n(&enabled,__ATOMIC_ACQUIRE)>>target)&1u;
}

void disp_restore_ev(void)
{
    int value=extension_settings_select(&config);
    u32 flags=value<0 ? 0u : (u32)value;
    if (flags&PER_OUTPUT) flags&=~PER_OUTPUT;
    else flags=(flags&1u ? 3u : 0u)|(flags&2u ? 12u : 0u);
    __atomic_store_n(&enabled,flags,__ATOMIC_RELEASE);
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_ev_display={
    .update_live=disp_exposure_update,.before_live_idle=disp_exposure_update
};
