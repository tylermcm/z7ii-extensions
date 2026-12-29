/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_AF_H
#define Z72_BIRD_AF_H

#include "subject_af.h"

extern __attribute__((visibility("hidden"))) const struct z72_subject_af_detector bird_detector;
#ifdef Z72_BIRD_S4
extern const struct z72_diagnostics_source bird_timing_diagnostics;
#endif
int bird_af_prepare(void);

#endif
