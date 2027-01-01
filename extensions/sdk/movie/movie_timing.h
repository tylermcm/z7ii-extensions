/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_TIMING_H
#define Z72_MOVIE_TIMING_H
#include "z72.h"

typedef z72_u32 (*z72_movie_finish)(z72_u32 context,z72_u32 flags);
struct z72_movie_timing {
    int (*active)(void);
    void (*record)(z72_u32 events);
    z72_u32 (*finish)(z72_u32 context,z72_u32 flags,z72_movie_finish next);
};
const struct z72_movie_timing *z72_active_movie_timing(void);
enum { Z72_MOVIE_RECORD_NATIVE=0x104a5aa3u, Z72_MUX_CONTROL=0xb1f2d858u, Z72_MUX_CONTROL_SLOT=0xb1811540u };
int z72_movie_dispatch_prepare(void);
void z72_movie_dispatch_install(void);
int z72_movie_ui_prepare(void);
void z72_movie_ui_install(void);
int z72_movie_capture_owned(void);
int z72_movie_record_owned(void);
int z72_movie_mux_owned(void);
int z72_movie_mux_ensure(void);
void z72_movie_before_mux_header(z72_u32 context);
#endif
