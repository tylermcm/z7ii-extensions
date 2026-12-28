/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_BOXES_MOVIE_H
#define Z72_SUBJECT_BOXES_MOVIE_H
#include "settings.h"
#include "movie_af.h"

enum { G2_NATIVE=4, G2_REC=4, G2_AREAS=10, G2_MASK=(1u<<G2_AREAS)-1,
       G2_FOCUS_MODES=3, G2_FOCUS_MASK=(1u<<G2_FOCUS_MODES)-1,
       G2_FIXED=1u<<12, G2_CYCLE=2u<<12, G2_DIRECTION=3u<<12, G2_SCREENSHOT=4u<<12,
       G2_FOCUS=5u<<12, G2_KIND=0xf000u };
extern const struct z72_menu_resources g2_resources;
int g2_install(void);
z72_u32 g2_native_value(z72_u32 key);
z72_u32 g2_binding(z72_u32 key);
int g2_save(z72_u32 key,z72_u32 binding);
int movie_boxes_switch(void);
int movie_boxes_view(void);
int movie_boxes_direction(z72_u32 button);
void movie_boxes_update(void);
#endif
