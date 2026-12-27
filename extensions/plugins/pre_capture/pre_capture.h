/* SPDX-License-Identifier: MIT */
#ifndef Z72_PRE_CAPTURE_H
#define Z72_PRE_CAPTURE_H

#include "features.h"
#include "extension_settings.h"

enum { PRE_TYPE_RAW_JPEG, PRE_TYPE_JPEG, PRE_TYPE_RAW };
/* The switch and JPEG bits retain their existing PREDEV.CFG positions. */
enum { PRE_JPEG_BIT=1u<<4, PRE_SWITCH_ON=1u<<5, PRE_RAW_BIT=1u<<6 };
enum { PRE_TYPE_BITS=PRE_JPEG_BIT|PRE_RAW_BIT, PRE_DEFAULT_OPTIONS=3u|(2u<<2)|PRE_JPEG_BIT };

static inline z72_u32 pre_capture_option_type(z72_u32 options)
{
    if (options&PRE_RAW_BIT) return PRE_TYPE_RAW;
    return options&PRE_JPEG_BIT ? PRE_TYPE_JPEG : PRE_TYPE_RAW_JPEG;
}

extern __attribute__((visibility("hidden"))) const struct z72_feature_setup z72_pre_capture_menu;

extern const struct extension_settings_profile pre_capture_profiles[];
int pre_capture_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
int pre_capture_saved_on(void);
void pre_capture_refresh_menu(void);
z72_u32 pre_capture_switch_on(void);
int pre_capture_can_enable(void);
void pre_capture_request_switch(int on);
int pre_capture_config_busy(void);
void pre_capture_apply_options(z72_u32 options);

#endif
