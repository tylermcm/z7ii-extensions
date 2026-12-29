/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_FACE_FRAME_H
#define Z72_SUBJECT_AF_FACE_FRAME_H

#include <stdint.h>
#include "af_mode.h"
#include "subject_af_types.h"

enum {
    ASSOC_OTHER_JOB, ASSOC_JOB_ERROR, ASSOC_STAGE_FLAGS, ASSOC_NO_SOURCE,
    ASSOC_OWNER, ASSOC_REFERENCE, ASSOC_SEQUENCE, ASSOC_AREA, ASSOC_LAYOUT,
    ASSOC_MODE, ASSOC_RING, ASSOC_DESCRIPTOR, ASSOC_NO_RESULT, ASSOC_CANDIDATE,
    ASSOC_RESULT_BUSY, ASSOC_DISABLED, ASSOC_LATE_MISMATCH, ASSOC_LATE_UNAVAILABLE
};

enum { Z72_MOVIE_AF_HEIGHT=216 };

static inline z72_u32 z72_af_luma_height(z72_u32 job,z72_u32 bank)
{
    const volatile uint16_t *layout=(const volatile uint16_t *)job;
    z72_u32 height=layout[0xbcu/2u];
    if (layout[0xbau/2u]!=Z72_SUBJECT_AF_WIDTH || layout[0xacu/2u]!=Z72_SUBJECT_AF_WIDTH) return 0;
    return height==Z72_SUBJECT_AF_HEIGHT || (bank==Z72_AF_MOVIE && height==Z72_MOVIE_AF_HEIGHT) ? height : 0;
}

/* C 1.70. The caller checks the job kind and owns its current gray plane. */
static inline unsigned z72_face_frame_status(z72_u32 job,z72_u32 frame,z72_u32 owner,
                                             z72_u32 image,z72_u32 area,z72_u32 height)
{
#define AF_U32(address) (*(const volatile z72_u32 *)(address))
#define AF_U8(address) (*(const volatile uint8_t *)(address))
    if (AF_U32(job+4) || AF_U32(job+0x80u)) return ASSOC_JOB_ERROR;
    if ((AF_U32(job+0x1cu)&0x21u)!=0x21u) return ASSOC_STAGE_FLAGS;
    if (!frame || AF_U32(job+0x184u)) return ASSOC_NO_SOURCE;
    if (owner!=frame) return ASSOC_OWNER;
    if (!(AF_U32(frame+0x14cu)&4u)) return ASSOC_REFERENCE;
    if (AF_U32(frame+8)!=AF_U32(job)) return ASSOC_SEQUENCE;
    if (AF_U8(job+0x178u)!=area) return ASSOC_AREA;
    if (!height) return ASSOC_LAYOUT;
    if (image-0xafc3dc00u>=4u*0x18000u || (image-0xafc3dc00u)%0x18000u) return ASSOC_RING;
    z72_u32 descriptor=AF_U32(frame+0x7cu);
    return descriptor && AF_U32(descriptor+0x44u)==image ? ASSOC_NO_RESULT : ASSOC_DESCRIPTOR;
#undef AF_U32
#undef AF_U8
}

#endif
