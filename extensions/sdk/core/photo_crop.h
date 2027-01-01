/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_CROP_H
#define Z72_PHOTO_CROP_H
#include "z72.h"
#include "crop_aspect.h"

/* Shared frame and capture state for viewfinder masks and digital zoom. */
z72_u32 z72_xpan_area(void); /* Frame currently shown in live view. */
void z72_xpan_set_teleconverter(z72_u32 area); /* Z72_VIEW_TELE_* or Z72_VIEW_ORIGINAL. */
int z72_xpan_photos_finished(void); /* GUI task: no photo was taken or written for about two seconds. */
z72_u32 z72_xpan_capture_area(void);
z72_u32 z72_xpan_live_source(void); /* Uncropped width and height, or zero. */
#endif
