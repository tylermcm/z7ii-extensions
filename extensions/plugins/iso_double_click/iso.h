/* SPDX-License-Identifier: MIT */
#ifndef Z72_ISO_H
#define Z72_ISO_H
#include "z72.h"

void iso_double_click_input(z72_u32 packet);
void iso_double_click_update(void);
z72_u32 iso_enabled(void);
int iso_set_enabled(z72_u32 enabled);
#endif
