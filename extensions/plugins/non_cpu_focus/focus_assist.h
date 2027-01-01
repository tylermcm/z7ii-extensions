/* SPDX-License-Identifier: MIT */
#ifndef Z72_FOCUS_ASSIST_H
#define Z72_FOCUS_ASSIST_H

#include "inline_call.h"
#include "services.h"

enum mf_direction { MF_DIRECTION_NONE, MF_DIRECTION_FARTHER, MF_DIRECTION_NEARER };
enum mf_ring_option { MF_RING_REVERSED=1u, MF_RING_PERSISTENT=2u };
enum { MF_RANGE_TOLERANCE=9400 };

int mf_assist_enabled(void);
void mf_assist_set_enabled(z72_u32 value);
int mf_rangefinder_enabled(void);
void mf_rangefinder_set_enabled(z72_u32 value);
z72_u32 mf_range_session(z72_u32 time);
int mf_rangefinder_confirmed(z72_u32 time);
__attribute__((visibility("hidden"))) enum mf_range_state mf_rangefinder_state(z72_u32 time);
enum z72_inline_result mf_rangefinder_install(void);
int mf_ring_option_enabled(enum mf_ring_option option);
int mf_ring_save_option(enum mf_ring_option option,int enabled);
z72_u32 mf_ring_badge(z72_u32 time); /* 0 hidden, 1 Nikon, 2 reversed. */
void mf_ring_load(void);
void mf_ring_input(z72_u32 packet);
void mf_update_shortcut(z72_u32 time,int live);
extern __attribute__((visibility("hidden"))) struct z72_f2_action mf_ring_action;
__attribute__((visibility("hidden"))) z72_u32 mf_session(void);
void mf_before_live(void);
void mf_after_live(void);
void mf_observe_frame(z72_u32 route,z72_u32 frame);
enum z72_inline_result mf_phase_install(void);
enum mf_direction mf_phase_direction(z72_u32 session,z72_u32 time);

#endif
