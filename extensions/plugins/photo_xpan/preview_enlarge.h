/* SPDX-License-Identifier: MIT */
#ifndef Z72_XPAN_PREVIEW_ENLARGE_H
#define Z72_XPAN_PREVIEW_ENLARGE_H

#include "crop_aspect.h"

/* One plane of a preview and a copy of it without the row ends. Rows outside
 * top..top+rows are black bars and stay. */
struct z72_enlarge_plane {
    uint8_t *pixels;
    const uint8_t *copy;
    uint32_t pitch,width,top,rows;
};

/* Fill the plane with the part inside the crop. A pair is one luma byte or an
 * interleaved UV pair. Width, pitch and both buffers are multiples of 4 bytes,
 * and lines has room for two rows. */
void z72_preview_enlarge(const struct z72_enlarge_plane *plane,const struct z72_crop_source *source,
                         const struct z72_aspect_crop *crop,uint32_t pair,uint8_t *lines);

#endif
