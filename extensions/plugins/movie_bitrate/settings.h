/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_BITRATE_SETTINGS_H
#define Z72_MOVIE_BITRATE_SETTINGS_H
#include "extension_settings.h"

extern const struct extension_settings_profile z72_bitrate_profiles[];
z72_u32 z72_bitrate_profile(void);
int z72_bitrate_save_profile(z72_u32 profile);
char z72_bitrate_settings_drive(void);

#endif
