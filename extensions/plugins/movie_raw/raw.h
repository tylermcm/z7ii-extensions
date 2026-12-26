/* SPDX-License-Identifier: MIT */
#ifndef Z72_RAW_RECORDER_H
#define Z72_RAW_RECORDER_H
#include "extension_settings.h"

#define RAW_CFG_SYNC_OFF (4u<<24)
#define RAW_DEFAULT_OPTIONS 0x01010085u

int raw_enabled(void);
int raw_irq_installed(void);
int raw_recording(void);
z72_u32 raw_options(void);
int raw_apply_options(z72_u32 options,int persist);
void raw_movie_ui(z72_u32 events,void (*next)(z72_u32));
void raw_update_live(void);
int raw_save_options(z72_u32 options);
extern const struct extension_settings_profile raw_settings_profiles[];
#endif
