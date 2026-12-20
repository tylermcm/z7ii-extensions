/* SPDX-License-Identifier: MIT */
#ifndef Z72_FACE_AF_INFERENCE_H
#define Z72_FACE_AF_INFERENCE_H

#include <stdint.h>
#include "subject_af_types.h"

enum { FACE_IMAGE_WIDTH=384, FACE_IMAGE_HEIGHT=256, FACE_NET_WIDTH=192, FACE_NET_HEIGHT=128 };

struct face_layer {
    const int8_t *weights;
    const int32_t *bias;
    unsigned inputs, outputs, kernel, stride, shift;
};

#ifndef FACE_AF_WEIGHTS_HEADER
#define FACE_AF_WEIGHTS_HEADER "head_af_weights.inc"
#endif
#include FACE_AF_WEIGHTS_HEADER

struct face_hit { unsigned x, y, width, height; int score; };

/* HWC work buffers with room for a zero border on each edge. */
struct face_workspace {
    int16_t even[(FACE_NET_WIDTH/2+2)*(FACE_NET_HEIGHT/2+2)*8];
    int16_t odd[(FACE_NET_WIDTH+2)*(FACE_NET_HEIGHT+2)];
};

static inline int face_clamp(int value, int low, int high)
{
    if (value<low) return low;
    return value>high ? high : value;
}

static void face_zero_border(int16_t *dest, unsigned width, unsigned height, unsigned channels)
{
    unsigned stride=(width+2)*channels;
    for (unsigned j=0; j<stride; ++j) dest[j]=dest[(height+1)*stride+j]=0;
    for (unsigned y=1; y<=height; ++y)
        for (unsigned j=0; j<channels; ++j)
            dest[y*stride+j]=dest[y*stride+(width+1)*channels+j]=0;
}

static void face_convolve(const struct face_layer *layer, const int16_t *source,
                          unsigned width, unsigned height, int16_t *dest)
{
    const unsigned in_stride=(width+2)*layer->inputs;
    width>>=layer->stride==2;
    height>>=layer->stride==2;
    const unsigned out_stride=(width+2)*layer->outputs;
    const int rounding=1<<(layer->shift-1);
    for (unsigned y=0; y<height; ++y) {
        int16_t *out=dest+(y+1)*out_stride+layer->outputs;
        for (unsigned x=0; x<width; ++x) {
            const int16_t *origin=source+y*layer->stride*in_stride+x*layer->stride*layer->inputs;
            const int8_t *weight=layer->weights;
            for (unsigned channel=0; channel<layer->outputs; ++channel) {
                int sum=layer->bias[channel]+rounding;
                const int16_t *row=origin;
                for (unsigned ky=0; ky<3; ++ky) {
                    for (unsigned k=0; k<3*layer->inputs; ++k) sum+=row[k]*weight[k];
                    weight+=3*layer->inputs;
                    row+=in_stride;
                }
                *out++=face_clamp(sum>>layer->shift,0,255);
            }
        }
    }
}

static int face_output(const struct face_layer *head,const int16_t *cell,unsigned channel)
{
    int value=head->bias[channel]+(1<<(head->shift-1));
    const int8_t *weight=head->weights+channel*head->inputs;
    for (unsigned k=0; k<head->inputs; ++k) value+=cell[k]*weight[k];
    return value>>head->shift;
}

static unsigned face_center(const struct face_layer *head,const int16_t *cell,unsigned channel,
                            unsigned grid,unsigned extent)
{
    int offset=face_clamp(face_output(head,cell,channel),-128,128);
    return face_clamp((int)(grid*16+8)+(offset*16>>8),0,extent-1);
}

#endif
