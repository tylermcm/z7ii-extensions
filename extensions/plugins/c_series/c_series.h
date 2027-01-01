/* SPDX-License-Identifier: MIT */
#ifndef Z72_C_SERIES_H
#define Z72_C_SERIES_H
#include "z72.h"

/* The release-mode module owns native confirmation and auto-apply. */
z72_u32 z72_c_release_count(void);
int z72_c_confirm(void);
int z72_c_confirm_ok(void);

/* Open Gate owns the FX ISP ring until the encoder has finished reading. */
int z72_og_burst_start(z72_u32 fps);
int z72_og_burst_ready(void);
int z72_og_burst_retire(void);
int z72_og_burst_source_valid(z72_u32 source,z72_u32 generation);
void z72_c_series_offer(z72_u32 y,z72_u32 uv,z72_u32 pitch,z72_u32 seq,z72_u32 generation);
#endif
