/* SPDX-License-Identifier: MIT */
#ifndef Z72_UNIFIED_AF_H
#define Z72_UNIFIED_AF_H
#include "subject_af.h"
int unified_af_enabled(z72_u32 bank);
extern __attribute__((visibility("hidden"))) const struct z72_subject_af_detector unified_detector;
#endif
