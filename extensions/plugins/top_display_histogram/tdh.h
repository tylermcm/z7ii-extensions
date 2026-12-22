/* SPDX-License-Identifier: MIT */
#ifndef Z72_TOP_DISPLAY_HISTOGRAM_H
#define Z72_TOP_DISPLAY_HISTOGRAM_H

/* Top display histogram camera test (docs/top-display-histogram-plan.md,
 * section 8). Built only with build_modules.py --top-display-test. */
#include "z72.h"

enum tdh_mode { TDH_OFF, TDH_ON, TDH_TEST_PATTERN, TDH_MODE_COUNT };

/* Snapshot layout shared with the z7ii-qemu research patch: signature in
 * 0x01..0x03, 64 four-bit bins, two per byte (high nibble = even bin), in the
 * 32 always-zero bytes listed in TDH_BIN_OFFSETS, in that order. */
enum { TDH_SIGNATURE_0='H', TDH_SIGNATURE_1='G', TDH_PAGE_HISTOGRAM=1, TDH_BINS=64, TDH_BIN_BYTES=32 };
#define TDH_BIN_OFFSETS \
    0x26,0x27,0x28,0x29,0x2a,0x2b, 0x33,0x34,0x35,0x36,0x37, 0x3b,0x3c,0x3d,0x3e,0x3f, \
    0x42,0x43,0x44,0x45,0x46,0x47, 0x53,0x54,0x55,0x56,0x57, 0x5f,0x60,0x61,0x62,0x63

z72_u32 tdh_mode(void);
int tdh_save_mode(z72_u32 mode);
void tdh_load_settings(void);
extern const struct z72_feature_setup tdh_menu;

/* Called by histogram_horizon on the GUI task after each successful native
 * 256-bin sample (test build only). Borrowed for the duration of the call. */
void tdh_offer_samples(const z72_u32 samples[256]);

#endif
