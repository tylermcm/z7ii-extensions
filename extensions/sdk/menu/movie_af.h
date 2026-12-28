/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_AF_H
#define Z72_MOVIE_AF_H
#include "z72.h"

/* C 1.70 movie menu, 0x10599506 and 0x10599d64. */
enum { MOVIE_AF_FOCUS=0xc29, MOVIE_AF_AREA=0xc2a, MOVIE_AF_WIDE=0xc3b, MOVIE_AF_AUTO=0xc3c };
static inline int movie_af_focus_supported(z72_u32 focus)
{
    return focus==1u || focus==2u || focus==4u;
}
#endif
