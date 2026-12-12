/* SPDX-License-Identifier: MIT */
#include "subject_af_peer.h"
#include "head.h"

__attribute__((visibility("hidden"))) int z72_people_af_infer(
    const unsigned char *frame,const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit)
{
    struct face_hit head;
    if (!portrait_head(frame,roi,&head)) return 0;
    *hit=(struct z72_subject_af_hit){
        z72_subject_af_fraction(head.x,Z72_SUBJECT_AF_WIDTH),z72_subject_af_fraction(head.y,Z72_SUBJECT_AF_HEIGHT),
        z72_subject_af_fraction(head.width,Z72_SUBJECT_AF_WIDTH),z72_subject_af_fraction(head.height,Z72_SUBJECT_AF_HEIGHT)
    };
    return 1;
}
