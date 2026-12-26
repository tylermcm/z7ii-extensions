/* SPDX-License-Identifier: MIT */
#define Z72_AF_FULL_FRAME
#include "bird_fixed_infer.h"
#include "aircraft_weights.h"
#include "../../extensions/plugins/aircraft_af/aircraft_model.h"

#if defined(_WIN32)
#define REPLAY_EXPORT __declspec(dllexport)
#else
#define REPLAY_EXPORT __attribute__((visibility("default")))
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

static void propose(int32_t out[5])
{
    const struct aircraft_box box=aircraft_propose(0,0,BIRD_FRAME_W,BIRD_FRAME_H);
    out[0]=box.score;
    out[1]=box.x;
    out[2]=box.y;
    out[3]=box.width;
    out[4]=box.height;
}

REPLAY_EXPORT void aircraft_replay_frame(const unsigned char *frame,int32_t out[5])
{
    bird_cascade_input(frame,0,0,1,BIRD_BODY_W,BIRD_BODY_H,8);
    propose(out);
}

REPLAY_EXPORT void aircraft_replay_features(const int16_t *features,unsigned count,int32_t *out)
{
    for (unsigned i=0;i<count;++i) {
        for (unsigned j=0;j<BIRD_BODY_CELLS;++j) {
            for (unsigned k=0;k<5;++k) bird_cascade_scratch[8*j+k]=features[5*j+k];
            for (unsigned k=5;k<8;++k) bird_cascade_scratch[8*j+k]=0;
        }
        propose(out);
        features+=5*BIRD_BODY_CELLS;
        out+=5;
    }
}
