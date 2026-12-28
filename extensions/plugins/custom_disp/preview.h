/* SPDX-License-Identifier: MIT */
#ifndef Z72_DISP_PREVIEW_H
#define Z72_DISP_PREVIEW_H
#include "disp.h"

enum { DISP_W=624, DISP_H=320, DISP_ROWS=5, DISP_RIGHT=380, DISP_PITCH=60,
       DISP_SPAN=DISP_ROWS*DISP_PITCH, DISP_PAD=(DISP_H-DISP_SPAN)/2 };
enum disp_field {
    DISPLAY1, DISPLAY2, DISPLAY3, DISPLAY4, DISPLAY5, INFO_APP, MASTER, NATIVE,
    SHUTTER, APERTURE, ISO, MODE, RELEASE, MOVIE_INFO, FOCUS, OTHER, FOCAL, EV,
    BATTERY, LEVEL, GRAPH, GRID, HIGHLIGHTS, AUDIO, RESET, FIELD_COUNT
};
struct disp_screen {
    enum disp_target target;
    z72_u32 page,layout,flags,selected,top,count,error,language,grid,offset;
    unsigned char fields[FIELD_COUNT];
};
z72_u32 disp_field_bit(enum disp_field field);
void disp_render(const struct disp_screen *screen,z72_u32 *pixels);
#endif
