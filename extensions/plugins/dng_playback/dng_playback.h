/* SPDX-License-Identifier: MIT */
#ifndef Z72_DNG_PLAYBACK_H
#define Z72_DNG_PLAYBACK_H
#include "z72.h"

/* Offsets in the 64-byte catalogue object. The firmware uses the low eleven type bits. */
enum { DNG_PREFIX=0x18, DNG_TYPES=0x1c, DNG_FLAG=0x8000, TIF_FLAG=0x4000, NEFX_FLAG=0x2000,
       NAMED_FLAGS=DNG_FLAG|TIF_FLAG|NEFX_FLAG };

/* A TIF or NEFX may carry a second root directory that only the camera follows: "Z72VIEW1",
 * its offset and the complement, in header bytes that no other reader uses. Everything else
 * keeps to the root pointer at offset 4. In a NEFX the first directory of the original NEF,
 * which the merge replaced, leaves the room. */
enum { VIEW_TIF=1008, VIEW_NEFX=8, VIEW_BYTES=16, VIEW_WORD0=0x5632375a, VIEW_WORD1=0x31574549 };
static inline z72_u32 dng_playback_view(const z72_u32 mark[4])
{
    return mark[0]==VIEW_WORD0 && mark[1]==VIEW_WORD1 && mark[3]==~mark[2] ? mark[2] : 0;
}

int dng_playback_ready(void); /* Nonzero while the camera accepts these files in DCIM. */
/* Read a card folder (0: all of them) again after a file was added to it. */
void dng_playback_refresh(z72_u32 card,z72_u32 number);

#endif
