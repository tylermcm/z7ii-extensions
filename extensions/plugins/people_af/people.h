/* SPDX-License-Identifier: MIT */
#ifndef Z72_PEOPLE_AF_H
#define Z72_PEOPLE_AF_H
#include "z72.h"

z72_u32 people_af_enabled_epoch(void);
int people_af_poll_current(z72_u32 focus,z72_u32 epoch);
int people_af_ready(void);
void people_af_install(void);
extern const struct z72_diagnostics_source people_af_diagnostics;

#endif
