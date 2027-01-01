/* SPDX-License-Identifier: MIT */
#ifndef Z72_TRAP_FOCUS_H
#define Z72_TRAP_FOCUS_H
#include "extension_settings.h"
#include "features.h"

#include "photo_release.h"

__attribute__((visibility("hidden"))) z72_u32 trap_options(void);
int trap_save(z72_u32 options);
int trap_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup trap_menu;
extern const struct extension_settings_profile trap_settings_profiles[];
#endif
