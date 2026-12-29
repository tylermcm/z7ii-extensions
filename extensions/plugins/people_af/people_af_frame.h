/* SPDX-License-Identifier: MIT */
#ifndef Z72_PEOPLE_AF_FRAME_H
#define Z72_PEOPLE_AF_FRAME_H

#include "subject_af_face_frame.h"

static inline unsigned people_af_frame(z72_u32 job,z72_u32 id,z72_u32 frame,z72_u32 owner,
                                      z72_u32 image,z72_u32 area)
{
    return id!=0x200 && id!=0x203 ? ASSOC_OTHER_JOB : z72_face_frame_status(job,frame,owner,image,area,z72_af_luma_height(job,Z72_AF_PHOTO));
}

#endif
