/* SPDX-License-Identifier: MIT */
#ifndef Z72_SERVICES_H
#define Z72_SERVICES_H
#include "z72.h"

enum mf_range_state { MF_RANGE_UNKNOWN, MF_RANGE_DEFOCUSED, MF_RANGE_CONFIRMED };
struct zoom_plan;

/* Published once, before prepare_hooks. Optional providers are absent when
 * disabled. Consumers keep their ordinary behavior without the integration. */
struct z72_services {
    z72_u32 (*mf_session)(void);
    enum mf_range_state (*mf_range)(z72_u32 time);
    z72_u32 (*trap_options)(void);
    int (*auto_armed)(void);
    z72_u32 (*pre_capture_on)(void);
    int (*hold_down)(void); /* The AF-area hold button (af_area_shortcut). */
    int (*hold_focus)(void);
    void (*hold_focus_changed)(void);
    z72_u32 (*wifi_options)(void);
    const struct zoom_plan *(*zoom_boxes)(z72_u32 output);
    z72_u32 (*zoom_crop)(void);
    int (*zoom_cropped)(z72_u32 size);
    int (*zoom_running)(void);
    z72_u32 (*lut_label)(void);
    z72_u32 (*picker_active)(void);
    z72_u32 (*film_label)(int combined);
    z72_u32 (*glow_label)(int combined);
    int (*stale_photo)(z72_u32 file,const z72_u32 *info);
    /* For Export log: a question about the metadata of a file, and the state of the hooks that see it. */
    void (*photo_metadata)(z72_u32 caller,z72_u32 file,z72_u32 cached,z72_u32 size);
    z72_u32 (*playback_hooks)(z72_u32 *retries);
    void (*movie_record)(z72_u32 events);
    z72_u32 (*movie_open)(void);
    z72_u32 (*movie_split)(void);
    z72_u32 (*movie_track)(z72_u32 context);
    int (*open_gate_rate)(z72_u32 rate);
    z72_u32 (*movie_wide)(void);
    z72_u32 (*filter_value)(void);
    int (*burst_snapshot)(int allow);
    int (*burst_browsing)(z72_u32 mode);
    int (*burst_visible)(z72_u32 id);
    z72_u32 (*burst_next_hidden)(z72_u32 directory,z72_u32 *cursor);
};
extern __attribute__((visibility("hidden"))) const struct z72_services *const z72_services;

#endif
