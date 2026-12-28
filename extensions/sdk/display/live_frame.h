/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_FRAME_H
#define Z72_LIVE_FRAME_H
#include "inline_call.h"

enum z72_inline_result z72_live_frame_install(void);
int z72_lcd_first_frame_pending(void);
struct z72_diagnostic_log;
void z72_lcd_first_frame_collect(struct z72_diagnostic_log *log);
#endif
