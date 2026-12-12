/* SPDX-License-Identifier: MIT */
#ifndef Z72_TRACKING_REACQUIRE_H
#define Z72_TRACKING_REACQUIRE_H
#include "features.h"

extern const struct z72_feature_setup reacquire_menu;
void reacquire_load(void);
void reacquire_reset_custom(void);
z72_u32 reacquire_enabled_epoch(void);
#endif
