/* SPDX-License-Identifier: MIT */
#include "lcd_presets.h"
static int (*policy)(void);
static int (*photo_grid)(void);
static unsigned (*display_options)(void);
void z72_lcd_presets_bind(int (*overlays)(void),unsigned (*options)(void))
{
    __atomic_store_n(&policy,overlays,__ATOMIC_RELEASE);
    __atomic_store_n(&display_options,options,__ATOMIC_RELEASE);
}
unsigned z72_lcd_display_options(void)
{
    unsigned (*current)(void)=__atomic_load_n(&display_options,__ATOMIC_ACQUIRE);
    return current ? current() : 0;
}
int z72_lcd_preset_overlays(void)
{
    int (*current)(void)=__atomic_load_n(&policy,__ATOMIC_ACQUIRE);
    return current ? current() : Z72_LCD_NATIVE;
}

void z72_lcd_bind_photo_grid(int (*style)(void))
{
    __atomic_store_n(&photo_grid,style,__ATOMIC_RELEASE);
}

int z72_lcd_photo_grid_style(void)
{
    int (*current)(void)=__atomic_load_n(&photo_grid,__ATOMIC_ACQUIRE);
    return current ? current() : Z72_LCD_NATIVE;
}

static int (*horizon)(void),(*waveform)(void);
void z72_lcd_bind_horizon(int (*install)(void)) { horizon=install; }
void z72_lcd_bind_waveform(int (*install)(void)) { waveform=install; }
int z72_lcd_prepare_options(unsigned options)
{
    if ((options&Z72_LCD_LEVEL_MASK) && (!horizon || !horizon())) return 0;
    if ((options&Z72_LCD_WAVEFORM) && (!waveform || !waveform())) return 0;
    return 1;
}
