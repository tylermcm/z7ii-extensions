/* SPDX-License-Identifier: MIT */
#ifndef Z72_RAW_INPUT_H
#define Z72_RAW_INPUT_H
#include "inline_call.h"

enum z72_inline_result z72_raw_input_install(void);
void z72_raw_input_movie_route(void (*map)(z72_u32 packet));
void z72_raw_input_route(void (*map)(z72_u32 packet));
#endif
