/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_CUSTOM_DISP_H
#define Z72_EXTENSION_CUSTOM_DISP_H
#include "features.h"
#include "lcd_presets.h"
/* In native page-property order. Each mode has LCD then EVF. */
enum disp_target { DISP_LCD, DISP_EVF, DISP_MOVIE_LCD, DISP_MOVIE_EVF, DISP_TARGETS };
enum { DISP_EV_WIDGET=14 };
enum disp_mode { DISP_PHOTO, DISP_MOVIE, DISP_MODES };
enum { DISP_LIVE_PAGES=5, DISP_CHOICES=6, DISP_MASTER=16, DISP_INFO_PAGE=32,
       DISP_FIFTH=64, DISP_PAGES_MASK=111, DISP_WORDS=7, DISP_NATIVE=6 };
/* Preserve the eight original per-page information bits. */
enum { DISP_SHUTTER=1, DISP_APERTURE=2, DISP_ISO=4, DISP_MODE=8,
       DISP_RELEASE=16, DISP_FOCUS=32, DISP_STATUS=64, DISP_FOCAL=Z72_LCD_FOCAL,
       DISP_INFO_MASK=255, DISP_GRID_MASK=7<<8, DISP_HISTOGRAM=1<<11,
       DISP_HORIZON=1<<12, DISP_HIGHLIGHTS=1<<13, DISP_AUDIO=1<<14, DISP_EV=1<<15 };
static inline enum disp_mode disp_mode_for(enum disp_target target)
{
    return target>=DISP_MOVIE_LCD ? DISP_MOVIE : DISP_PHOTO;
}
static inline z72_u32 disp_choices(enum disp_target target)
{
    return target==DISP_LCD ? DISP_CHOICES : DISP_LIVE_PAGES;
}
z72_u32 disp_settings(enum disp_target target);
z72_u32 disp_components(enum disp_target target,z72_u32 page);
static inline z72_u32 disp_page_bit(z72_u32 page)
{
    return page==DISP_LIVE_PAGES ? DISP_INFO_PAGE : page==4 ? DISP_FIFTH : 1u<<page;
}
z72_u32 disp_default_layout(enum disp_target target,z72_u32 page);
z72_u32 disp_native_options(enum disp_target target);
int disp_save_layout(enum disp_target target,const z72_u32 *words);
void disp_load_defaults(void);
void disp_settings_changed(enum disp_target target);
enum disp_target disp_target_for(enum disp_mode mode,z72_u32 output);
int disp_exposure_page(enum disp_mode mode);
int disp_exposure_active(enum disp_target target);
int disp_exposure_enabled(enum disp_target target);
void disp_exposure_update(void);
void disp_restore_ev(void);
extern const struct z72_feature_setup disp_menu;
extern const struct z72_menu_input_client disp_input __attribute__((visibility("hidden")));
int disp_load(enum disp_target target);
int disp_save_page(enum disp_target target,z72_u32 page);
z72_u32 disp_customized(enum disp_mode mode); /* A display of this mode differs from its default. */
int disp_reset_photo(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
int disp_reset_movie(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]);
#endif
