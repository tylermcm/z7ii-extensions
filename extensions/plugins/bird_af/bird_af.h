/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_AF_H
#define Z72_BIRD_AF_H

#include "subject_af.h"

enum {
    BIRD_AF_FOCUS=Z72_SUBJECT_AF_FOCUS, BIRD_AF_WIDE=Z72_SUBJECT_AF_WIDE,
    BIRD_AF_AUTO=Z72_SUBJECT_AF_AUTO, BIRD_AF_NATIVE_SUBJECT=Z72_SUBJECT_AF_BACKING
};

static inline int bird_af_focus_supported(z72_u32 mode)
{
    return z72_subject_af_focus_supported(mode);
}

extern __attribute__((visibility("hidden"))) const struct z72_subject_af_detector bird_detector;
#ifdef Z72_BIRD_S4
extern const struct z72_diagnostics_source bird_timing_diagnostics;
#endif
int bird_af_prepare(void);
static inline void bird_af_set_area(z72_u32 area) { z72_subject_af_set(&bird_detector,area); }

#endif
