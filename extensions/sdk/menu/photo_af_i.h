/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_I_H
#define Z72_PHOTO_AF_I_H
#include "i_menu.h"
int z72_photo_af_i_prepare(void);
int z72_af_i_handles(z72_u32 key);
int z72_af_i_open(void);
extern __attribute__((visibility("hidden"))) const struct z72_i_menu_client z72_photo_af_i;
#endif
