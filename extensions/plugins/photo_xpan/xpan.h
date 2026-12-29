/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_XPAN_H
#define Z72_PHOTO_XPAN_H
#include "aspect.h"
#include "features.h"

enum { Z72_XPAN_SHADE=0x81010101u }; /* The dark frame on the display overlay. */

z72_u32 z72_xpan_area(void);
int z72_xpan_save(z72_u32 value);
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup z72_xpan_menu;

int z72_xpan_crop_enabled(void);
int z72_xpan_save_crop(z72_u32 enabled);
int z72_xpan_jpeg_update(void);
z72_u32 z72_xpan_capture_area(void);
z72_u32 z72_xpan_live_source_height(void);
int z72_xpan_jpeg_playback_ready(void);
/* Playback task: does the camera's metadata of a cropped NEF have the size of the whole photo? */
int z72_xpan_stale_metadata(z72_u32 file,const z72_u32 *info);
extern __attribute__((visibility("hidden"))) const struct z72_playback_client z72_xpan_playback_client;
int z72_xpan_nef_xmp_ready(void);
void z72_xpan_nef_xmp_peer(z72_u32 event,z72_u32 packet);

#endif
