/* SPDX-License-Identifier: MIT */
#ifndef Z72_FILTER_H
#define Z72_FILTER_H
#include "features.h"
#include "playback.h"
#include "playback_criteria.h"
extern const struct z72_feature_setup filter_setup;
extern const struct z72_playback_i_menu filter_i_menu;
int filter_menu_ready(void);
z72_u32 filter_value(void);
int filter_save(z72_u32 value);
#endif
