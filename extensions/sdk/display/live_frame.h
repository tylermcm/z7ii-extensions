/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_FRAME_H
#define Z72_LIVE_FRAME_H
#include "inline_call.h"

enum z72_inline_result z72_live_frame_install(void);
/* Only inside observe_display_frame: the packet native code is about to send. Do not change it. */
const void *z72_live_frame_packet(void);
#endif
