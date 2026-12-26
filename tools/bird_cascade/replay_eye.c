/* SPDX-License-Identifier: MIT */
#define BIRD_CASCADE_TRIAL
#define BIRD_EYE_WEIGHTS <bird_eye_weights.h>
#include "bird_fixed_infer.h"
#include "bird_eye_infer.h"

static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned w,unsigned h,
                               const struct bird_fixed_layer *layer,int relu)
{
    (void)src;
    (void)dst;
    (void)w;
    (void)h;
    (void)layer;
    (void)relu;
    return 0;
}

#ifdef _WIN32
__declspec(dllexport)
#endif
void z72_main(const unsigned char *frame,const int head[3],int pick[3])
{
    bird_eye_locate(frame,head[0],head[1],head[2],pick);
}
