/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_HEAD_SMLAD_H
#define PORTRAIT_HEAD_SMLAD_H
#include "../bird_af/bird_dot4.h"
#include "head_smlad_weights.inc"

/* The first layer has one channel and keeps the original kernel.
 * The other layers have input/output counts divisible by four. */
static void portrait_conv(unsigned i,const struct face_layer *layer,const int16_t *source,
                          unsigned width,unsigned height,int16_t *dest)
{
    if (!i) {
        face_convolve(layer,source,width,height,dest);
        return;
    }
    unsigned inputs=layer->inputs,outputs=layer->outputs,stride=layer->stride;
    unsigned in_row=(width+2)*inputs;
    width>>=stride==2;
    height>>=stride==2;
    unsigned out_row=(width+2)*outputs;
    int rounding=1<<(layer->shift-1);
    for (unsigned y=0;y<height;++y) {
        int16_t *out=dest+(y+1)*out_row+outputs;
        for (unsigned x=0;x<width;++x) {
            const int16_t *src=source+y*stride*in_row+x*stride*inputs;
            const bird_short *taps=head_smlad_weights[i-1];
            for (unsigned c=0;c<outputs;c+=4) {
                int sums[4]={layer->bias[c]+rounding,layer->bias[c+1]+rounding,
                             layer->bias[c+2]+rounding,layer->bias[c+3]+rounding};
                for (unsigned ky=0;ky<3;++ky) {
                    bird_dot4(src+ky*in_row,taps,3*inputs/4,sums);
                    taps+=12*inputs;
                }
                for (unsigned lane=0;lane<4;++lane)
                    *out++=face_clamp(sums[lane]>>layer->shift,0,255);
            }
        }
    }
}
#endif
