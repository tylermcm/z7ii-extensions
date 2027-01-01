/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_DRAW_H
#define Z72_LIVE_DRAW_H
#include "z72.h"
#include "inline_call.h"

/* C 1.70 has one layout pass for 64 widgets. A registered owner must
 * forward its widget to the native layout function exactly once. */
enum z72_inline_result z72_live_layout_install(z72_u32 widget,void (*layout)(z72_u32));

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
