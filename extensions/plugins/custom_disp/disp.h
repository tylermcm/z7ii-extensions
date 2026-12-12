/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_CUSTOM_DISP_H
#define Z72_EXTENSION_CUSTOM_DISP_H
#include "features.h"
/* DISP_MASTER is kept set in every saved record (format marker since the
 * master switch was removed); the custom cycle runs while any word differs
 * from its default. */
enum { DISP_LIVE_PAGES=4, DISP_CHOICES=5, DISP_MASTER=16, DISP_INFO_PAGE=32, DISP_PAGES_MASK=47 };
/* Page words: eight information switches, grid style, then three overlays. */
enum { DISP_DETAILS=255, DISP_GRID_MASK=7<<8, DISP_HISTOGRAM=1<<11,
       DISP_HORIZON=1<<12, DISP_HIGHLIGHTS=1<<13 };
z72_u32 disp_settings(void);
z72_u32 disp_components(z72_u32 page);
int disp_save_flags(z72_u32 value);
int disp_save_components(z72_u32 page,z72_u32 value);
int disp_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
void disp_settings_changed(void);
extern const struct z72_feature_setup disp_menu;
z72_u32 disp_customized(void);
/* A Display still at its default is the camera's own screen N (Nikon draws it). */
z72_u32 disp_stock(z72_u32 page);
int disp_load(void);
int disp_save_page(z72_u32 page);
#endif
