/* SPDX-License-Identifier: MIT */
#ifndef Z72_USB_DEV_STAGE_H
#define Z72_USB_DEV_STAGE_H

#include "z72.h"

int z72_stage_install(void);
const void *z72_stage_operation(z72_u32 packet_kind);
void z72_stage_abort(void);

#endif
