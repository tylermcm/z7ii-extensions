/* SPDX-License-Identifier: MIT */
#ifndef Z72_USER_SETTINGS_H
#define Z72_USER_SETTINGS_H

#include "z72.h"

int z72_user_settings_load(void);
void z72_user_settings_publish(void);
void z72_user_settings_update(void);
void z72_user_settings_finish_resets(void);
z72_u32 z72_user_settings_slot(void); /* Dial position in use: zero for a regular mode, or 1 to 3 for U1 to U3. */

#endif
