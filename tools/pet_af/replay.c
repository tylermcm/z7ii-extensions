/* SPDX-License-Identifier: MIT */
#define Z72_AF_FULL_FRAME
#include "bird_fixed_infer.h"
#include "pet_weights.h"

#if defined(_WIN32)
#define REPLAY_EXPORT __declspec(dllexport)
#else
#define REPLAY_EXPORT __attribute__((visibility("default")))
#endif

struct pet_box { int score; unsigned x,y,width,height; };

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

static unsigned pet_offset(int logit)
{
    /* Round 8*sigmoid(logit/512) to the nearest input pixel. */
    static const int16_t thresholds[]={-1386,-750,-403,-128,129,404,751,1387};
    unsigned offset=0;
    while (offset<8 && logit>=thresholds[offset]) ++offset;
    return offset;
}

static struct pet_box pet_propose(unsigned left,unsigned top,unsigned right,unsigned bottom)
{
    bird_cascade_forward(BIRD_BODY_W,BIRD_BODY_H,pet_layers);
    struct pet_box best={.score=-32768};
    for (unsigned y=0;y<BIRD_BODY_H;++y) for (unsigned x=0;x<BIRD_BODY_W;++x) {
        const int16_t *v=bird_cascade_output+8*(y*BIRD_BODY_W+x);
        if (v[0]<=best.score) continue;
        unsigned px=bird_fixed_clamp(8*x+pet_offset(v[1]),0,BIRD_FRAME_W-1);
        unsigned py=bird_fixed_clamp(8*y+pet_offset(v[2]),0,BIRD_FRAME_H-1);
        if (px<left || px>=right || py<top || py>=bottom) continue;
        best=(struct pet_box){v[0],px,py,bird_cascade_extent(v[3]),bird_cascade_extent(v[4])};
    }
    return best;
}

static void propose(int32_t out[5])
{
    const struct pet_box box=pet_propose(0,0,BIRD_FRAME_W,BIRD_FRAME_H);
    out[0]=box.score;
    out[1]=box.x;
    out[2]=box.y;
    out[3]=box.width;
    out[4]=box.height;
}

REPLAY_EXPORT void pet_replay_frame(const unsigned char *frame,int32_t out[5])
{
    bird_cascade_input(frame,0,0,1,BIRD_BODY_W,BIRD_BODY_H,8);
    propose(out);
}

REPLAY_EXPORT void pet_replay_features(const int16_t *features,unsigned count,int32_t *out)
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

/* Entry point used for Cortex-A7 Unicorn parity checks via tools/module.py. */
REPLAY_EXPORT void z72_main(const unsigned char *frame,int32_t out[5])
{
    pet_replay_frame(frame,out);
}
