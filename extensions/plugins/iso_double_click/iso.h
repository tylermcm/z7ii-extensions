/* SPDX-License-Identifier: MIT */
#ifndef Z72_ISO_H
#define Z72_ISO_H
#include "features.h"

z72_u32 iso_enabled(void);
int iso_set_enabled(z72_u32 enabled);
int iso_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
extern const struct z72_feature_setup iso_setup;
#endif
