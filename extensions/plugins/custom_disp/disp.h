/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_CUSTOM_DISP_H
#define Z72_EXTENSION_CUSTOM_DISP_H
#include "features.h"
enum disp_target { DISP_LCD, DISP_EVF, DISP_TARGETS };
enum { DISP_EV_WIDGET=14 };
enum disp_mode { DISP_PHOTO, DISP_MOVIE, DISP_MODES };
/* DISP_MASTER is kept set in every saved record (format marker since the
 * master switch was removed); the custom cycle of an output runs while any of
 * its words differs from its default. */
enum { DISP_LIVE_PAGES=4, DISP_CHOICES=5, DISP_MASTER=16, DISP_INFO_PAGE=32, DISP_PAGES_MASK=47 };
/* Page words: two information groups (a nibble each, kept from the former
 * single switches), grid style, then three overlays. */
enum { DISP_BASIC=0x0f, DISP_DETAILED=0xf0, DISP_INFO_MASK=DISP_BASIC|DISP_DETAILED,
       DISP_GRID_MASK=7<<8, DISP_HISTOGRAM=1<<11,
       DISP_HORIZON=1<<12, DISP_HIGHLIGHTS=1<<13 };
static inline z72_u32 disp_choices(enum disp_target target)
{
    return target==DISP_LCD ? DISP_CHOICES : DISP_LIVE_PAGES;
}
z72_u32 disp_settings(enum disp_target target);
z72_u32 disp_components(enum disp_target target,z72_u32 page);
int disp_save_flags(enum disp_target target,z72_u32 value);
int disp_save_components(enum disp_target target,z72_u32 page,z72_u32 value);
int disp_reset_monitor(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
int disp_reset_viewfinder(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
void disp_settings_changed(void);
int disp_exposure_page(enum disp_mode mode);
int disp_exposure_enabled(enum disp_mode mode);
void disp_exposure_update(void);
extern const struct z72_feature_setup disp_menu;
z72_u32 disp_customized(enum disp_target target);
/* A Display still at its default is the camera's own screen N (Nikon draws it). */
z72_u32 disp_stock(enum disp_target target,z72_u32 page);
int disp_load(enum disp_target target);
int disp_save_page(enum disp_target target,z72_u32 page);
#endif
