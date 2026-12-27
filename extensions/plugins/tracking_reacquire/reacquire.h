/* SPDX-License-Identifier: MIT */
#ifndef Z72_TRACKING_REACQUIRE_H
#define Z72_TRACKING_REACQUIRE_H
#include "extension_settings.h"
#include "features.h"

extern const struct z72_feature_setup reacquire_menu;
extern const struct extension_settings_profile reacquire_profiles[];
int reacquire_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
z72_u32 reacquire_enabled_epoch(void);
#endif
