/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_MENU_H
#define Z72_MOVIE_MENU_H
#include "z72.h"

struct z72_menu_page;
struct z72_feature_setup;
int z72_movie_menu_prepare(struct z72_menu_page *first);
void z72_movie_menu_publish(void);
void z72_movie_menu_refresh_status(const struct z72_feature_setup *setup);
void z72_movie_menu_row_status(z72_u32 *cell,z72_u32 row,z72_u32 value);
void z72_movie_menu_switch_status(z72_u32 *cell,z72_u32 row,z72_u32 enabled);
#endif
