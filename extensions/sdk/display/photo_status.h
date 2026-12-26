/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_STATUS_H
#define Z72_PHOTO_STATUS_H
#include "display_state.h"
#include "lcd_orientation.h"

enum {
    Z72_PHOTO_STATUS_COUNT=3, Z72_PHOTO_STATUS_SIZE=36, Z72_PHOTO_STATUS_STEP=40,
    Z72_PHOTO_STATUS_WIDTH=Z72_PHOTO_STATUS_SIZE+(Z72_PHOTO_STATUS_COUNT-1)*Z72_PHOTO_STATUS_STEP,
    Z72_PHOTO_STATUS_LCD_X=600, Z72_PHOTO_STATUS_LCD_Y=90, /* Above i: the native elements under i (y 188-228) are repainted when AF starts and cut the icons off. */
    Z72_PHOTO_STATUS_LCD_FALLBACK_X=480,
    /* Below the vibration reduction icon and the focal length (y up to 224), above DLY (y 273). */
    Z72_PHOTO_STATUS_LEFT_X=4, Z72_PHOTO_STATUS_LEFT_Y=230,
    /* The left icon of the viewfinder is one line of text in the black bar above the picture. */
    Z72_PHOTO_STATUS_BAR_WIDTH=64
};

static inline int z72_photo_status_lcd_box(struct z72_lcd_box box)
{
    int offset=box.x-Z72_PHOTO_STATUS_LCD_X;
    if (offset<0) offset=box.x-Z72_PHOTO_STATUS_LCD_FALLBACK_X;
    return box.y==Z72_PHOTO_STATUS_LCD_Y && box.w==Z72_PHOTO_STATUS_SIZE &&
        box.h==Z72_PHOTO_STATUS_SIZE && offset>=0 &&
        offset<Z72_PHOTO_STATUS_COUNT*Z72_PHOTO_STATUS_STEP && offset%Z72_PHOTO_STATUS_STEP==0;
}

static inline int z72_photo_status_left_box(struct z72_lcd_box box)
{
    return box.x==Z72_PHOTO_STATUS_LEFT_X && box.y==Z72_PHOTO_STATUS_LEFT_Y &&
        box.w==Z72_PHOTO_STATUS_SIZE && box.h==Z72_PHOTO_STATUS_SIZE;
}

void z72_live_status_update(z72_u32 output_before);
/* Repaint the status icons on the next GUI passes (DISP preset change). */
void z72_photo_status_invalidate(void);
#endif
