/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_BATTERY_H
#define Z72_EXTENSION_BATTERY_H
#include "features.h"

int battery_enabled(void);
int battery_ready(void);
void battery_before_live(void);
int battery_queue_live_draw(void);
void battery_after_live(void);
z72_u32 battery_draw(volatile z72_u32 *message);
#endif
