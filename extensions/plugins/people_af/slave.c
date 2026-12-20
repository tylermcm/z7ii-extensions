/* SPDX-License-Identifier: MIT */
#include "head.h"

__attribute__((visibility("hidden"))) int z72_people_af_infer(
    const unsigned char *pixels,const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit)
{
#ifdef Z72_BIRD_S4
    if (!joint_begin()) return 0;
#endif
    struct face_hit box;
    unsigned source=joint_detect(pixels,roi,&box);
#ifdef Z72_BIRD_S4
    if (JOINT_READ(joint_job.state)!=JOINT_IDLE) return 0;
    joint_work.target=source;
    z72_subject_af_report_work(&joint_work);
#endif
    if (!source) return 0;
    *hit=(struct z72_subject_af_hit){
        z72_subject_af_fraction(box.x,384),z72_subject_af_fraction(box.y,256),
        z72_subject_af_fraction(box.width,384),z72_subject_af_fraction(box.height,256)
    };
    return 1;
}
