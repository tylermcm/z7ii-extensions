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
#define FACE_AF_WEIGHTS_HEADER "face_af_weights.inc"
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

#ifndef FACE_AF_CONVOLVE
#define FACE_AF_CONVOLVE(i,layer,source,width,height,dest) face_convolve(layer,source,width,height,dest)
#endif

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

/* Use the grayscale image copied while the original recognition task owns it.
 * Buffers alternate to keep the padded input of every layer independent. */
static int face_detect(struct face_workspace *work,const unsigned char *frame,
                       const struct z72_subject_af_roi *roi,struct face_hit *hit)
{
    face_zero_border(work->odd,FACE_NET_WIDTH,FACE_NET_HEIGHT,1);
    for (unsigned y=0; y<FACE_NET_HEIGHT; ++y) {
        const unsigned char *row=frame+2*y*FACE_IMAGE_WIDTH;
        int16_t *out=work->odd+(y+1)*(FACE_NET_WIDTH+2)+1;
        for (unsigned x=0; x<FACE_IMAGE_WIDTH; x+=2)
            *out++=((row[x]+row[x+1]+row[FACE_IMAGE_WIDTH+x]+row[FACE_IMAGE_WIDTH+x+1]+2)>>2)-128;
    }
    unsigned width=FACE_NET_WIDTH, height=FACE_NET_HEIGHT;
    /* Each tensor gets its own zero border. Layer dimensions differ even when
     * they share an address, so clear the destination region before use. */
    for (unsigned i=0; i<5; ++i) {
        const struct face_layer *layer=&face_layers[i];
        const int16_t *source=i%2 ? work->even : work->odd;
        int16_t *dest=i%2 ? work->odd : work->even;
        unsigned shift=layer->stride==2;
        unsigned dest_width=width>>shift, dest_height=height>>shift;
        face_zero_border(dest,dest_width,dest_height,layer->outputs);
        FACE_AF_CONVOLVE(i,layer,source,width,height,dest);
        width=dest_width;
        height=dest_height;
    }

    const struct face_layer *head=&face_layers[5];
    const unsigned stride=(width+2)*head->inputs;
    const int16_t *best=0;
    int peak=-0x7fffffff;
    unsigned bx=0,by=0;
    int limited=roi->left || roi->top || roi->right!=FACE_IMAGE_WIDTH || roi->bottom!=FACE_IMAGE_HEIGHT;
    for (unsigned y=0; y<height; ++y) {
        const int16_t *cell=work->even+(y+1)*stride+head->inputs;
        for (unsigned x=0; x<width; ++x, cell+=head->inputs) {
            int score=face_output(head,cell,0);
            if (score>peak) {
                if (limited && (score<FACE_LOGIT_THRESHOLD || !z72_subject_af_contains(roi,
                    face_center(head,cell,1,x,FACE_IMAGE_WIDTH),face_center(head,cell,2,y,FACE_IMAGE_HEIGHT))))
                    continue;
                peak=score;
                best=cell;
                bx=x;
                by=y;
            }
        }
    }
    *hit=(struct face_hit){0,0,0,0,peak};
    if (peak<FACE_LOGIT_THRESHOLD) return 0;
    hit->x=face_center(head,best,1,bx,FACE_IMAGE_WIDTH);
    hit->y=face_center(head,best,2,by,FACE_IMAGE_HEIGHT);
    unsigned size=face_clamp(face_output(head,best,3),0,256);
    hit->width=(size*size*FACE_IMAGE_WIDTH)>>16;
    size=face_clamp(face_output(head,best,4),0,256);
    hit->height=(size*size*FACE_IMAGE_HEIGHT)>>16;
    return hit->width>=2 && hit->height>=2;
}

#endif
