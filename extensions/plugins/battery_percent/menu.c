/* SPDX-License-Identifier: MIT */
#include "battery.h"
#include "lcd_presets.h"

int battery_enabled(void) { return (z72_lcd_display_options()&Z72_LCD_BATTERY)!=0; }

__attribute__((visibility("hidden"))) const struct z72_feature z72_battery_percent={
    .prepare_hooks=battery_ready,
    .queue_live_draw=battery_queue_live_draw,
    .update_live=battery_before_live,.after_live=battery_after_live,.handle_draw=battery_draw
};
