/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_ENTRY_H
#define Z72_PIXEL_MERGE_ENTRY_H

#include "z72.h"

z72_u32 z72_pixel_merge_label(void);
z72_u32 z72_pixel_merge_open(const z72_u32 *parent,const z72_u32 *callbacks);
/* Show the merges of Synthesis that playback does not list yet. */
z72_u32 z72_pixel_merge_earlier_label(void);
z72_u32 z72_pixel_merge_earlier_open(const z72_u32 *parent,const z72_u32 *callbacks);

#endif
