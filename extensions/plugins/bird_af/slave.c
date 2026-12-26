/* SPDX-License-Identifier: MIT */
#include "subject_af_peer.h"

#ifdef Z72_BIRD_S4
#include "bird_twostage_infer.h"
#else
#define BIRD_CASCADE_TRIAL
#include "bird_cascade_live.h"
static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                               const struct bird_fixed_layer *layer,int relu)
{
    (void)src; (void)dst; (void)width; (void)height; (void)layer; (void)relu;
    return 0;
}
#endif

int z72_bird_af_infer(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                      struct z72_subject_af_hit *hit)
{
#ifdef Z72_BIRD_S4
    struct z72_subject_af_peer_eye eye;
    int target=bird_twostage_detect(frame,roi,0,0,hit,&eye);
    struct z72_subject_af_work work;
    work.tag=Z72_BIRD_WORK_TAG;
    work.rows=0;
    work.assisted=0;
    work.core_mask=2u;
    work.target=(uint32_t)target;
    z72_subject_af_report_work(&work);
    if (eye.tag==Z72_BIRD_EYE_TAG) z72_subject_af_report_eye(&eye);
    return target!=0;
#else
    return bird_cascade_detect(frame,roi,0,0,hit);
#endif
}
