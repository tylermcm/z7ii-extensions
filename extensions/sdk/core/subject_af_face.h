/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_FACE_H
#define Z72_SUBJECT_AF_FACE_H

#include "subject_af_types.h"
#include "z72.h"

enum { Z72_FACE_PEOPLE=1, Z72_FACE_ANIMALS=2 };
enum { Z72_FACE_COUNT=0x1c4u, Z72_FACE_ENTRIES=0x1c8u };

z72_u32 z72_subject_af_face_epoch(unsigned subject);
void z72_face_dispatch(z72_u32 job,z72_u32 focus,z72_u32 area,unsigned subject);
int z72_face_stage_ready(unsigned subject);
void z72_face_stage_register(unsigned subject,void (*supplement)(z72_u32 job,z72_u32 focus,z72_u32 area));
z72_u32 z72_face_focus(void); /* Opaque focus and selector token. */
z72_u32 z72_face_area(z72_u32 focus,unsigned subject);
const unsigned char *z72_face_input(z72_u32 job,z72_u32 focus,z72_u32 area,
                                    struct z72_subject_af_roi *roi,z72_u32 *height);
void z72_face_copy_luma(unsigned char *out,const unsigned char *image,z72_u32 height);
/* Fill the first slot. The caller publishes its count after any eye updates. */
void z72_face_write(z72_u32 job,unsigned x,unsigned y,unsigned width,unsigned height);

#endif
