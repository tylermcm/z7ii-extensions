/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_BOXES_SETTINGS_H
#define Z72_SUBJECT_BOXES_SETTINGS_H

#include "f2_menu.h"

extern const struct z72_feature_setup subject_boxes_menu;
extern __attribute__((visibility("hidden"))) struct z72_f2_action subject_boxes_directions[];
extern const struct z72_menu_resources subject_boxes_resources;
void subject_boxes_load_settings(void);
int subject_boxes_switch_enabled(void);

#endif
