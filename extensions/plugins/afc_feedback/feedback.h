/* SPDX-License-Identifier: MIT */
#ifndef Z72_AFC_FEEDBACK_H
#define Z72_AFC_FEEDBACK_H

#include "features.h"

enum focus_beep_mode { FOCUS_BEEP_AF_S, FOCUS_BEEP_AF_C, FOCUS_BEEP_BOTH, FOCUS_BEEP_COUNT };

z72_u32 focus_beep_mode(void);
int focus_beep_save(z72_u32 mode);
int focus_beep_once(void);
int focus_beep_save_once(int enabled);
void focus_beep_hold_changed(void); /* AF-ON from an f2 button went down or up. */
int focus_beep_menu_prepare(void);
int focus_beep_menu_publish(void);
extern const struct z72_menu_resources focus_beep_resources;

#endif
