/* SPDX-License-Identifier: MIT */
#ifndef Z72_AF_AREA_SHORTCUT_H
#define Z72_AF_AREA_SHORTCUT_H
#include "f2_menu.h"
#include "photo_af.h"
z72_u32 af_shortcut_target(z72_u32 button);
int af_shortcut_save(z72_u32 button,z72_u32 target);
void af_shortcut_load(void);
extern __attribute__((visibility("hidden"))) const struct z72_f2_action af_action;

/* While a button is held: another native AF area plus AF-ON (hold.c). */
z72_u32 af_hold_target(z72_u32 button);
int af_hold_save(z72_u32 button,z72_u32 target);
void af_hold_load(void);
void af_hold_raw(z72_u32 packet); /* Physical keys. */
void af_hold_input(z72_u32 packet); /* Input task. */
void af_hold_update(void); /* GUI task. */
int af_hold_down(void);
int af_hold_wants_focus(void); /* Read by the AF-ON engine in trap_focus. */
extern __attribute__((visibility("hidden"))) struct z72_f2_action af_hold_action;
extern __attribute__((visibility("hidden"))) const struct z72_menu_resources af_hold_resources;
extern __attribute__((visibility("hidden"))) const struct z72_diagnostics_source af_hold_diagnostics;
#endif
