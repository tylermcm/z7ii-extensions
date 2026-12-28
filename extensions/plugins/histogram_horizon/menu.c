/* SPDX-License-Identifier: MIT */
#include "histogram.h"
#include "lcd_presets.h"

z72_u32 histogram_mode(void)
{
    return (z72_lcd_display_options()&Z72_LCD_WAVEFORM) ? EXPOSURE_WAVEFORM : EXPOSURE_HISTOGRAM;
}
