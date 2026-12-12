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
int trap_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
int trap_available(void);
/* Shared burst engine (Auto capture). Request and cancel are posted to the
 * native input task; busy stays set until the last shot is released. */
int trap_request_burst(z72_u32 shots);
void trap_cancel_burst(void);
int trap_burst_busy(void);
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup trap_menu;
#endif
