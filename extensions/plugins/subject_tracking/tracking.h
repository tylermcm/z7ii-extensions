/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_TRACKING_H
#define Z72_SUBJECT_TRACKING_H
#include "z72.h"

/* Read-only to AF worker clients. A new selection gets a new token. Zero
 * means that this feature does not own the current live tracking session. */
z72_u32 subject_tracking_live_session(void);
#endif
