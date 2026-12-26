/* SPDX-License-Identifier: MIT */
#ifndef Z72_FRAMING_GRID_GUIDES_H
#define Z72_FRAMING_GRID_GUIDES_H
#include "grid.h"
#include "guide_underlay.h"
#include "features.h"

int grid_guides_prepare(void);
int grid_guides_available(void);
void grid_guides_update(void);
int grid_guides_reset(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
__attribute__((visibility("hidden"))) z72_u32 grid_guide_draw(volatile z72_u32 *message);
/* Path in 1/16 pixel on the 720 x 480 layer, and anchor pixel indices. */
z72_u32 grid_guide_build(z72_u32 style,int *xy,unsigned char *commands,
                         z72_u32 *anchors,z72_u32 *anchor_count);
#endif
