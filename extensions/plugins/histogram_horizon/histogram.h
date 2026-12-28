/* SPDX-License-Identifier: MIT */
#ifndef Z72_HISTOGRAM_HORIZON_H
#define Z72_HISTOGRAM_HORIZON_H

#include "features.h"
enum { HISTOGRAM_STATE=0xb202bc38u, HISTOGRAM_BINS=0xb202c9fcu, HISTOGRAM_CONTROL=0xb181f87cu };
enum { EXPOSURE_HISTOGRAM, EXPOSURE_WAVEFORM };
enum waveform_view { WAVEFORM_HIDDEN, WAVEFORM_PHOTO, WAVEFORM_MOVIE };
enum { WAVEFORM_COLUMNS=64, WAVEFORM_LEVELS=32 };
typedef unsigned char waveform_plot[WAVEFORM_LEVELS][WAVEFORM_COLUMNS];

z72_u32 histogram_mode(void);
enum waveform_view histogram_waveform_view(void);
__attribute__((visibility("hidden"))) int waveform_install(void);
void waveform_observe_frame(z72_u32 route,z72_u32 frame);
int waveform_painter_install(void);
int waveform_copy(waveform_plot plot,z72_u32 output,z72_u32 orientation,enum waveform_view view);
z72_u32 histogram_lcd_orientation(void);
void histogram_clear_rotated(z72_u32 orientation,int live);
z72_u32 histogram_draw_rotated(z72_u32 orientation);

#endif
