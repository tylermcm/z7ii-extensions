/* SPDX-License-Identifier: MIT */
#ifndef Z72_WIFI_SETTINGS_MODULE_H
#define Z72_WIFI_SETTINGS_MODULE_H

#include "features.h"
#include "wifi_regions.h"

typedef z72_u32 u32;

__attribute__((visibility("hidden"))) u32 wifi_settings_options(void);
void wifi_settings_load(void);
int wifi_settings_save(u32 options);

extern __attribute__((visibility("hidden"))) const struct z72_feature_setup wifi_settings_menu;

#endif
