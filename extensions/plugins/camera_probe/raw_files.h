/* SPDX-License-Identifier: MIT */
/* Test builds only. A teleconverter crop inside the RAW file needs to know how
 * the camera lays out a NEF just before it writes the card. This only reads. */
#ifndef Z72_PROBE_RAW_FILES_H
#define Z72_PROBE_RAW_FILES_H
#include "diagnostics.h"
#include "features.h"

void probe_raw_peer(z72_u32 event,z72_u32 packet);
z72_u32 probe_raw_local(z72_u32 event,z72_u32 argument);
z72_u32 probe_raw_closed(z72_u32 event,z72_u32 argument);
z72_u32 probe_raw_files(void);
void probe_raw_collect(struct z72_diagnostic_log *log);

#endif
