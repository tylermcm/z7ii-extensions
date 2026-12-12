/* SPDX-License-Identifier: MIT */
#ifndef Z72_LCD_PRESETS_H
#define Z72_LCD_PRESETS_H
enum { Z72_LCD_NATIVE=-1, Z72_LCD_HISTOGRAM=4, Z72_LCD_HIGHLIGHTS=16 };
/* Framing-grid style in bits 8..10, matching the d12 renderer. FOLLOW keeps
 * its stored value 5; 6x6 uses the next free value. */
enum { Z72_LCD_GRID_OFF, Z72_LCD_GRID_FOUR, Z72_LCD_GRID_THIRDS, Z72_LCD_GRID_GOLDEN,
       Z72_LCD_GRID_TWO, Z72_LCD_GRID_FOLLOW, Z72_LCD_GRID_SIX, Z72_LCD_GRID_SHIFT=8 };
static inline unsigned z72_lcd_grid_style(int overlays)
{
    return overlays==Z72_LCD_NATIVE ? Z72_LCD_GRID_FOLLOW : ((unsigned)overlays>>Z72_LCD_GRID_SHIFT)&7u;
}
/* A photo-LCD page can filter overlays. Their owners still apply camera
 * readiness rules and their own saved settings on each output. */
void z72_lcd_presets_bind(int (*overlays)(void));
int z72_lcd_preset_overlays(void);
#endif
