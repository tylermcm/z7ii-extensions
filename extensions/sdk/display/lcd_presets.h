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
/* The active LCD or EVF preset filters overlays. Owners still apply
 * readiness rules and their own saved settings on each output. */
enum { Z72_LCD_FOCAL=1u<<7, Z72_LCD_BATTERY=1u<<17, Z72_LCD_WAVEFORM=1u<<18,
       Z72_LCD_LEVEL_SHIFT=19, Z72_LCD_LEVEL_MASK=3u<<Z72_LCD_LEVEL_SHIFT };
void z72_lcd_presets_bind(int (*overlays)(void),unsigned (*options)(void));
unsigned z72_lcd_display_options(void);
/* The horizon and waveform owners register their own lazy hook installers. */
void z72_lcd_bind_horizon(int (*install)(void));
void z72_lcd_bind_waveform(int (*install)(void));
int z72_lcd_prepare_options(unsigned options);
/* The framing-grid owner supplies the effective d12 style for previews. */
unsigned z72_lcd_default_grid(void);
int z72_lcd_preset_overlays(void);
/* Photo LCD grid policy also applies during transient capture display states.
 * Returns a grid style, or Z72_LCD_NATIVE outside a custom photo LCD page. */
void z72_lcd_bind_photo_grid(int (*style)(void));
int z72_lcd_photo_grid_style(void);
#endif
