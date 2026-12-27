/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_HIGHLIGHTS_H
#define Z72_PHOTO_HIGHLIGHTS_H
#include "features.h"
enum { ZEBRA_DEFAULT=4 }; /* Off, 248. */
z72_u32 zebra_settings(void); /* pattern in bits 0..1, threshold index in bits 2..4 */
int zebra_save(z72_u32 pattern,z72_u32 threshold);
extern const struct z72_feature_setup zebra_setup;
int zebra_menu_ready(void);
void zebra_install(void);
void zebra_live(void);
void zebra_packet_update(enum z72_display_channel channel,void *message);
int zebra_packet_cancel(const void *message);
void zebra_packet_complete(z72_u32 command,z72_u32 result);
#endif
