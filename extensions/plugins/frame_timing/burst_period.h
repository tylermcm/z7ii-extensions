/* SPDX-License-Identifier: MIT */
#ifndef Z72_BURST_PERIOD_H
#define Z72_BURST_PERIOD_H

#include "z72.h"

/* Burst period test (build_modules.py --frame-timing --burst-period MS).
 * Linked only into that test build, together with the frame timing logger. */
enum z72_burst_period_status {
    Z72_BURST_PERIOD_MISSING, Z72_BURST_PERIOD_ON, Z72_BURST_PERIOD_MISMATCH
};

void z72_burst_period_install(void);
enum z72_burst_period_status z72_burst_period_status(void);

/* Supplied by the logger: one record per call of Nikon's interval function. */
void z72_frame_timing_period(z72_u32 caller,z72_u32 index,z72_u32 nikon_ms,z72_u32 returned_ms);

#endif
