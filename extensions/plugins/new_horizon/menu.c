/* SPDX-License-Identifier: MIT */
#include "horizon.h"
#include "features.h"
#include "lcd_presets.h"

z72_u32 horizon_style(void)
{
    return (z72_lcd_display_options()&Z72_LCD_LEVEL_MASK)>>Z72_LCD_LEVEL_SHIFT;
}

static int prepare(void)
{
    z72_lcd_bind_horizon(horizon_install);
    return 1;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_new_horizon={.prepare_hooks=prepare};
