/* SPDX-License-Identifier: MIT */
#ifndef Z72_TRAP_FOCUS_H
#define Z72_TRAP_FOCUS_H
#include "features.h"

enum { TRAP_ENABLED=1, TRAP_START_SHIFT=1, TRAP_START_MASK=3, TRAP_SHOTS_SHIFT=3,
       TRAP_SHUTTER=0, TRAP_AF_ON, TRAP_EITHER, TRAP_CONTINUOUS,
       TRAP_DEFAULT=TRAP_EITHER<<TRAP_START_SHIFT, TRAP_SHOT_OPTIONS=7 };
void trap_load(void);
z72_u32 trap_options(void);
int trap_save(z72_u32 options);
void trap_reset_custom(void);
int trap_available(void);
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup trap_menu;
#endif
