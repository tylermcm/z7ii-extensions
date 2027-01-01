/* SPDX-License-Identifier: MIT */
#ifndef Z72_PLAYBACK_H
#define Z72_PLAYBACK_H
#include "z72.h"

struct z72_playback_client {
    z72_u32 (*target)(z72_u32 site,z72_u32 original);
    int (*configure)(void);
};
extern __attribute__((visibility("hidden"))) const struct z72_playback_client z72_catalog_client;
void z72_catalog_snapshot(void);
z72_u32 z72_playback_translate(z72_u32 address);
int z72_playback_patch_call(z72_u32 site,z72_u32 target);
/* One call veneer can serve multiple sites with the same destination. */
int z72_playback_patch_calls(const z72_u32 *sites,z72_u32 count,z72_u32 target);
int z72_playback_prepare(void);
void z72_playback_publish(void);
#endif
