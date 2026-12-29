/* SPDX-License-Identifier: MIT */
#ifndef Z72_CUSTOM_WIDE_AF_H
#define Z72_CUSTOM_WIDE_AF_H
#include "features.h"
#include "subject.h"
#include "display_state.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum { WIDE_MIN=5, WIDE_STOCK=20, WIDE_FIXED_MAX=25, WIDE_MAX=40,
       WIDE_SMALL_SIZE=1, /* Outside the packed C1/C2 dimensions. */
       WIDE_DEFAULT_SIZE=WIDE_STOCK|(WIDE_STOCK<<8) };
enum { TEXT_ROOT,TEXT_C1,TEXT_C2,TEXT_SUBJECT,TEXT_PEOPLE,TEXT_ANIMALS,TEXT_OFF,
       TEXT_SIZE,TEXT_DONE,TEXT_COUNT };

extern const struct z72_feature_setup wide_menu,wide_movie_menu;
u32 wide_movie_size(unsigned index);
int wide_movie_save(unsigned index,u32 size,u32 subject);
int wide_af_scaled_extent(int stock,int steps,int extent);
int wide_af_fit_start(int start,int low,int high);
u32 wide_geometry_ready(void);
u32 wide_geometry_set(u32 width,u32 height);
int wide_geometry_transfer_small(void);
void wide_geometry_cancel_focus_transfer(void);
int wide_small_display_size(int width,int height,short *w,short *h);
u32 wide_geometry_clear(void);
u32 wide_display_ready(void);
void wide_display_install(void);
void wide_display_update(void);
extern const struct z72_diagnostics_source wide_display_diagnostics;
u32 wide_af_live_scale(void);
u32 wide_size(unsigned index);
u32 wide_subject(unsigned index);
int wide_save_preset(unsigned index,u32 size,u32 subject);
#endif
