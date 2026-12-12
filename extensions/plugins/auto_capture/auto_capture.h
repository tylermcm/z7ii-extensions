/* SPDX-License-Identifier: MIT */
#ifndef Z72_AUTO_CAPTURE_H
#define Z72_AUTO_CAPTURE_H
#include "features.h"
#include "auto_logic.h"

void auto_load(void);
z72_u32 auto_options(void);
int auto_save(z72_u32 options);
/* Armed lives in RAM only: every power-on starts disarmed. */
int auto_armed(void);
int auto_arm(void);
void auto_disarm(z72_u32 reason);
int auto_available(void);
/* Disarm reasons kept in the log; 2 and 3 (button, shutter) are retired. */
enum { AUTO_DISARM_MENU=1, AUTO_DISARM_SETTINGS=4 };
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup auto_menu;
#endif
