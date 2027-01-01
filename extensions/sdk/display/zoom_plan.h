/* SPDX-License-Identifier: MIT */
#ifndef Z72_ZOOM_PLAN_H
#define Z72_ZOOM_PLAN_H
#include "services.h"

/* Enlarged live view: the display shows the area that a photo keeps. It
 * follows the factor in use and changes only the display, never the photo. */
enum { ZOOM_OFF, ZOOM_1_4, ZOOM_2_0, ZOOM_STEPS }; /* As TELE_*. */
enum { ZOOM_LCD, ZOOM_EVF, ZOOM_DISPLAYS, ZOOM_SITES=6, ZOOM_UNIT=4096 };

/* Part of a frame and where it goes, as two halves per word (low, high):
 * width and height, left and top, then the target's first and last corner. */
struct zoom_picture { z72_u32 size,corner,start,end; };
struct zoom_plan {
    struct zoom_picture native,shown;
    z72_u32 ratio;  /* Numerator | denominator<<8, as in the display registers. Zero: not possible. */
    z72_u32 scale;  /* Enlargement compared with normal live view, in 1/ZOOM_UNIT. */
    int x,y;        /* First corner of the whole enlarged picture, in 1/ZOOM_UNIT of the target's sides. */
};

static inline const struct zoom_plan *z72_zoom_boxes(z72_u32 output)
{
    return z72_services->zoom_boxes ? z72_services->zoom_boxes(output) : 0;
}
#endif
