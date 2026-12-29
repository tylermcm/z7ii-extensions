/* SPDX-License-Identifier: MIT */
#ifndef Z72_BURST_H
#define Z72_BURST_H
#include "z72.h"

int burst_playback_enabled(void);
int burst_playback_set_enabled(z72_u32 value);

/* The filtered playback client owns the shared catalogue seek and count. */
int burst_snapshot(int allow);
int burst_browsing(z72_u32 mode);
int burst_visible(z72_u32 id);
z72_u32 burst_next_hidden(z72_u32 directory, z72_u32 *cursor);
#endif
