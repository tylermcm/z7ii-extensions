/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_DRAW_H
#define Z72_LIVE_DRAW_H
#include "z72.h"

struct z72_diagnostic_log;
/* Only true after a complete native photo live-view pass. Safe on display tasks. */
int z72_live_photo_ready(void);
/* During the first LCD layout, a retained overlay may request a dirty
 * flag reset for the following draw in the same native GUI pass. */
int z72_live_defer_lcd_paint(void (*redraw)(void));
void z72_live_draw_begin(void);
void z72_live_draw_end(void);
void z72_live_draw_background(z72_u32 output,z72_u32 previous);
void z72_live_draw_collect(struct z72_diagnostic_log *log);
void z72_overlay_present(void);
#endif
