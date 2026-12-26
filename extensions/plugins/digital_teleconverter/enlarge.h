/* SPDX-License-Identifier: MIT */
#ifndef Z72_TELECONVERTER_ENLARGE_H
#define Z72_TELECONVERTER_ENLARGE_H
#include "z72.h"

/* Enlarges the middle of a live view frame (NV12, video range) to the size of
 * the whole picture, in the memory of the same frame. The display then gets a
 * frame of the size and at the address it expects. */
struct enlarge_shape {
    z72_u32 pitch,left,top,width,height;  /* The visible picture inside the frame. */
    z72_u32 num,den;                      /* 2/1 or 11/8. */
    z72_u32 side,edge;                    /* Black columns and rows at each end: not in the photo. */
};

/* Sizes and corner are two halves, width or left first. The photo keeps the
 * part `kept` of `whole`. False when this frame cannot be enlarged here. */
int enlarge_shape(struct enlarge_shape *shape,z72_u32 pitch,z72_u32 size,z72_u32 corner,int twice,
                  z72_u32 kept,z72_u32 whole);
/* False when this memory still holds an enlarged frame, which stays as it is. */
int enlarge_frame(const struct enlarge_shape *shape,z72_u32 y,z72_u32 uv,int smooth,int cached);
/* What is still in place when the display takes the frame: bit 0 the first
 * row, bit 1 the last one. The camera may not write after the frame is handed over. */
z72_u32 enlarge_intact(const struct enlarge_shape *shape,z72_u32 y);
#endif
