/* SPDX-License-Identifier: MIT */
#ifndef Z72_TRAP_FOCUS_H
#define Z72_TRAP_FOCUS_H
#include "extension_settings.h"
#include "features.h"

enum { TRAP_ENABLED=1, TRAP_START_SHIFT=1, TRAP_START_MASK=3, TRAP_SHOTS_SHIFT=3,
       TRAP_SHUTTER=0, TRAP_AF_ON, TRAP_EITHER, TRAP_CONTINUOUS,
       TRAP_DEFAULT=TRAP_EITHER<<TRAP_START_SHIFT, TRAP_SHOT_OPTIONS=7 };
z72_u32 trap_options(void);
int trap_save(z72_u32 options);
int trap_available(void);
/* Shared burst engine (Auto capture). Request and cancel are posted to the
 * native input task; busy stays set until the last shot is released. */
int trap_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
int trap_request_burst(z72_u32 shots,z72_u32 manual_epoch);
void trap_cancel_burst(void);
int trap_burst_busy(void);
/* Hold the half-press and AF-ON for Auto capture's focus-first release; off
 * releases both once no burst is running. Ours is nonzero while trap owns
 * either (or a hold is asked for), so neither counts as the user's. */
void trap_hold_half(int on,z72_u32 manual_epoch);
int trap_half_ours(void);
int trap_afon_ours(void);
/* AF-ON follows af_hold_wants_focus() (af_area_shortcut). Call after it changes. */
void trap_button_focus(void);
int trap_button_focus_down(void);
/* Physical shutter/AF-ON state and the latest manual press generation. */
int trap_manual_input(void);
z72_u32 trap_manual_epoch(void);
/* Latest AF report: 1 not in focus, 2 in focus, 0 none yet; *when is its
 * tick in ms, modulo 2^30. */
enum { TRAP_FOCUS_NONE, TRAP_FOCUS_LOST, TRAP_FOCUS_READY };
int trap_focus_report(z72_u32 *when);
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup trap_menu;
extern const struct extension_settings_profile trap_settings_profiles[];
#endif
