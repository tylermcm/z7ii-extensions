/* SPDX-License-Identifier: MIT. Independent owner fork, C 1.70. */
#ifndef Z72_MENU_PLACEMENT_H
#define Z72_MENU_PLACEMENT_H
#include "features.h"
enum z72_menu_host { Z72_HOST_SETUP, Z72_HOST_PHOTO, Z72_HOST_MOVIE, Z72_HOST_PLAYBACK,
                     Z72_HOST_A, Z72_HOST_D, Z72_HOST_F, Z72_HOST_DISP, Z72_HOST_COUNT };
#define Z72_ANCHOR_END 0xffffu
struct z72_placement { z72_u32 feature,host,anchor,order; };
/* setup is the feature's, or its movie row's (features.h). */
struct z72_placed_row { z72_u32 feature,row,id; const struct z72_feature_setup *setup; };
void z72_placement_init(void);
void z72_placement_submenu(const z72_u32 *header);
z72_u32 z72_placement_feature_host(z72_u32 feature); /* Z72_HOST_COUNT without a row. */
z72_u32 z72_placement_count(z72_u32 host);
/* Rows of the loaded modules the policy may put in a host, known before settings and visibility. */
z72_u32 z72_placement_planned(z72_u32 host);
/* Custom Settings numbering (a/d/f hosts): code of an added row, displayed code
 * of a stock row after mid-group inserts, display index of a stock row, and the
 * stock group bounds [first,end) in the shared list. */
z72_u32 z72_placement_code(z72_u32 host,z72_u32 ordinal);
z72_u32 z72_placement_stock_code(z72_u32 host,z72_u32 stock_row);
z72_u32 z72_placement_stock_row(z72_u32 host,z72_u32 stock_row);
z72_u32 z72_placement_group_first(z72_u32 host);
z72_u32 z72_placement_group_end(z72_u32 host);
struct z72_placed_row z72_placement_row(z72_u32 host,z72_u32 ordinal);
void z72_placement_copy_stock(z72_u32 host,z72_u32 dest[][7],z72_u32 *maps,
                             const z72_u32 source[][7],const z72_u32 *source_maps,z72_u32 count);
/* Maps are the host's published event maps, one per display row; events is the
 * entry count of the added rows' maps, which keep Z72_HELP_EXTRA_EVENTS spare. */
struct z72_menu_page z72_placement_bind(z72_u32 host,z72_u32 rows[][7],const z72_u32 *maps,
                                        z72_u32 events,z72_open_setup_choice open);
void z72_placement_refresh(const struct z72_feature_setup *setup);
void z72_placement_status_parent(z72_u32 *cell,z72_u32 *parent,z72_u32 *row);
struct z72_menu_page z72_feature_menu_bind_one(z72_u32 feature,int movie,z72_u32 row[7],z72_u32 (*map)[4],
                                              z72_u32 events,z72_u32 index,z72_open_setup_choice open);
#endif
