/* SPDX-License-Identifier: MIT */
#ifndef Z72_FRAMING_GRID_H
#define Z72_FRAMING_GRID_H
#include "features.h"

#include "lcd_presets.h"
/* Values 0..6 (except FOLLOW) are Nikon hardware line grids and match the
 * Custom DISP 3-bit field. Values from GRID_GUIDE_FIRST are OpenVG guides,
 * stored only in GRIDDEV.CFG (d13). */
enum grid_style { GRID_OFF=Z72_LCD_GRID_OFF, GRID_FOUR=Z72_LCD_GRID_FOUR,
                  GRID_THIRDS=Z72_LCD_GRID_THIRDS, GRID_GOLDEN=Z72_LCD_GRID_GOLDEN,
                  GRID_TWO=Z72_LCD_GRID_TWO, GRID_SIX=Z72_LCD_GRID_SIX,
                  GRID_GUIDE_FIRST=8, GRID_SPIRAL=GRID_GUIDE_FIRST, /* four mirrors, 8..11 */
                  GRID_TRIANGLES=GRID_SPIRAL+4,                    /* two orientations, 12..13 */
                  GRID_DYNAMIC=GRID_TRIANGLES+2,                   /* 14 */
                  GRID_STYLE_LIMIT };
static inline int grid_is_lines(z72_u32 style)
{
    return style<Z72_LCD_GRID_FOLLOW || style==GRID_SIX;
}
static inline int grid_is_guide(z72_u32 style)
{
    return style>=GRID_GUIDE_FIRST && style<GRID_STYLE_LIMIT;
}
z72_u32 grid_style(void);
int grid_save(z72_u32 style);
int grid_menu_prepare(void);
void grid_menu_publish(void);
const char *grid_menu_value(void); /* d13 right-column text, or zero for Nikon's. */
extern const struct z72_menu_resources grid_resources;
#endif
