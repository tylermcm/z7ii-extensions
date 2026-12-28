/* SPDX-License-Identifier: MIT */
#ifndef Z72_FOCAL_LENGTH_H
#define Z72_FOCAL_LENGTH_H
#include "features.h"
int focal_ready(void);
void focal_before_live(void);
int focal_queue_live_draw(void);
void focal_after_live(void);
int focal_enabled(void);
#endif
