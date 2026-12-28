/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_WIDE_H
#define Z72_MOVIE_WIDE_H
#include "z72.h"

/* GUI only. The preset owner serializes photo and movie AF bank changes. */
z72_u32 wide_movie_active(void);
z72_u32 wide_movie_subject(unsigned index);
int wide_movie_select(unsigned preset);
#endif
