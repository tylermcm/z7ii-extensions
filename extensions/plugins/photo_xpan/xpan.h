/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_XPAN_H
#define Z72_PHOTO_XPAN_H
#include "aspect.h"
#include "features.h"

enum { Z72_XPAN_SHADE=0x81010101u }; /* The dark frame on the display overlay. */

z72_u32 z72_xpan_area(void); /* Frame currently shown in live view. */
z72_u32 z72_xpan_selection(void); /* Saved Viewfinder area, also while the teleconverter replaces it. */
z72_u32 z72_xpan_teleconverter(void);
void z72_xpan_set_teleconverter(z72_u32 area); /* Z72_VIEW_TELE_* or Z72_VIEW_ORIGINAL. */
int z72_xpan_save(z72_u32 value);
int z72_xpan_photo_live(void); /* Normal photo live view: no menu, playback, magnifier or movie. */
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup z72_xpan_menu;

int z72_xpan_crop_enabled(void);
int z72_xpan_save_crop(z72_u32 enabled);
void z72_xpan_jpeg_update(void);
int z72_xpan_photos_finished(void); /* GUI task: no photo was taken or written for about two seconds. */
extern __attribute__((visibility("hidden"))) const struct z72_photo_capture_events z72_xpan_photo_events;
z72_u32 z72_xpan_capture_area(void);
z72_u32 z72_xpan_live_source(void); /* Uncropped width and height, or zero. */
int z72_xpan_jpeg_playback_ready(void);
/* Playback task: does the camera's metadata of a cropped NEF have the size of the whole photo? */
int z72_xpan_stale_metadata(z72_u32 file,const z72_u32 *info);
extern __attribute__((visibility("hidden"))) const struct z72_diagnostics_source z72_xpan_playback_diagnostics;
/* For Export log: the camera asked whether it has the metadata of a file in memory. */
void z72_xpan_log_metadata(z72_u32 caller,z72_u32 file,z72_u32 cached,z72_u32 size);
z72_u32 z72_open_gate_playback_state(z72_u32 *retries); /* For Export log. */
extern __attribute__((visibility("hidden"))) const struct z72_playback_client z72_xpan_playback_client;
int z72_xpan_nef_xmp_ready(void);
void z72_xpan_nef_xmp_peer(z72_u32 event,z72_u32 packet);

#endif
