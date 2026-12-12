/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_STATUS_H
#define Z72_PHOTO_STATUS_H
#include "display_state.h"
#include "lcd_orientation.h"

enum {
    Z72_PHOTO_STATUS_COUNT=3, Z72_PHOTO_STATUS_SIZE=36, Z72_PHOTO_STATUS_STEP=40,
    Z72_PHOTO_STATUS_WIDTH=Z72_PHOTO_STATUS_SIZE+(Z72_PHOTO_STATUS_COUNT-1)*Z72_PHOTO_STATUS_STEP,
    Z72_PHOTO_STATUS_LCD_X=600, Z72_PHOTO_STATUS_LCD_Y=90, /* Above i, below the image-quality line; the elements under i (y 188-228) are repainted by AF. */
    Z72_PHOTO_STATUS_LCD_FALLBACK_X=480
};

static inline int z72_photo_status_lcd_box(struct z72_lcd_box box)
{
    int offset=box.x-Z72_PHOTO_STATUS_LCD_X;
    if (offset<0) offset=box.x-Z72_PHOTO_STATUS_LCD_FALLBACK_X;
    return box.y==Z72_PHOTO_STATUS_LCD_Y && box.w==Z72_PHOTO_STATUS_SIZE &&
        box.h==Z72_PHOTO_STATUS_SIZE && offset>=0 &&
        offset<Z72_PHOTO_STATUS_COUNT*Z72_PHOTO_STATUS_STEP && offset%Z72_PHOTO_STATUS_STEP==0;
}

void z72_photo_status_update(z72_u32 output_before);
/* Repaint the status icons on the next GUI passes (DISP preset change). */
void z72_photo_status_invalidate(void);
/* A feature holding the half-press or AF-ON: repaint while it is held. */
void z72_photo_status_focus_hold(int on);
struct z72_diagnostic_log;
/* Status-row overlap probe (which native objects cover the icons at AF start). */
void z72_photo_status_report(struct z72_diagnostic_log *log);
#endif
