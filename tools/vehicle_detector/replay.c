/* Replay the car weights using the bird AF full-frame Q9 kernel. */
#define BIRD_CASCADE_TRIAL
#include "bird_fixed_infer.h"
#include "vehicle_weights.h"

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

#if defined(_WIN32)
__declspec(dllexport)
#endif
void z72_main(const unsigned char *frame,int16_t *peaks)
{
    bird_cascade_input(frame,0,0,1,BIRD_BODY_W,BIRD_BODY_H,8);
    bird_cascade_forward(BIRD_BODY_W,BIRD_BODY_H,vehicle_layers);
    unsigned best=0;
    for (unsigned i=1;i<BIRD_BODY_CELLS;++i) {
        if (bird_cascade_output[8*i]>bird_cascade_output[8*best]) best=i;
    }
    peaks[0]=(int16_t)best;
    for (unsigned i=0;i<5;++i) peaks[1+i]=bird_cascade_output[8*best+i];
}
