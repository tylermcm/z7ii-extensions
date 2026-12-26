/* SPDX-License-Identifier: MIT */
#define Z72_AF_FULL_FRAME
#define Z72_BIRD_JOINT
#define BIRD_JOINT_WEIGHTS <bird_joint_weights.h>
#include "subject_af_types.h"
#include "bird_fixed_infer.h"
#include "bird_joint_select.h"

#ifdef _WIN32
#define REPLAY_EXPORT __declspec(dllexport)
#else
#define REPLAY_EXPORT
#endif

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

REPLAY_EXPORT void bird_replay_joint(const unsigned char *frame,struct bird_joint_result *result,
                                   const struct z72_subject_af_roi *roi)
{
    *result=bird_joint_locate(frame,roi);
}

#if defined(BIRD_JOINT_BODY_GATE) || defined(BIRD_JOINT_SUPPORT)
REPLAY_EXPORT void bird_replay_pick(const struct bird_joint_result *result,struct bird_direct_pick *pick)
{
    *pick=bird_joint_selected(*result);
}

REPLAY_EXPORT void bird_replay_detect(const unsigned char *frame,struct bird_direct_pick *pick,
                                    const struct z72_subject_af_roi *roi)
{
    *pick=bird_joint_selected(bird_joint_locate(frame,roi));
}

REPLAY_EXPORT void z72_main(const unsigned char *frame,int16_t *tensor,const struct z72_subject_af_roi *roi)
{
    struct bird_joint_result result=bird_joint_locate(frame,roi);
    struct bird_direct_pick pick=bird_joint_selected(result);
#ifdef BIRD_JOINT_FINE
    unsigned n=BIRD_FINE_CELLS*BIRD_JOINT_CHANNELS;
    for (unsigned i=0;i<n;++i) tensor[i]=bird_cascade_output[i];
    for (unsigned i=0;i<BIRD_BODY_CELLS*5;++i) tensor[n+i]=bird_cascade_fine[i];
    n+=BIRD_BODY_CELLS*5;
#else
    unsigned n=BIRD_BODY_CELLS*BIRD_JOINT_CHANNELS;
    for (unsigned i=0;i<n;++i) tensor[i]=bird_cascade_output[i];
#endif
    *(struct bird_direct_pick *)(tensor+n)=pick;
}
#endif
