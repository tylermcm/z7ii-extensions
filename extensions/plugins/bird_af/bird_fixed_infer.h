/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_FIXED_INFER_H
#define Z72_BIRD_FIXED_INFER_H

#include <stdint.h>
#include "bird_dot4.h"
#if defined(BIRD_CASCADE_TRIAL) || defined(Z72_AF_FULL_FRAME)
#define Z72_FIXED_FULL_FRAME
#endif

struct bird_fixed_layer {
    const int16_t *weights;
    const int32_t *bias;
    unsigned in,out,kernel,stride,depthwise;
#ifdef Z72_FIXED_FULL_FRAME
    unsigned weight_shift;
#endif
};

static int bird_fixed_clamp(int value,int low,int high)
{
    return value<low ? low : value>high ? high : value;
}

static int16_t bird_fixed_activation(int value,int relu)
{
#if defined(Z72_BIRD_S4) && defined(__arm__)
    if (relu) __asm__("usat %0, #13, %1" : "=r"(value) : "r"(value) : "cc");
    else __asm__("ssat %0, #14, %1" : "=r"(value) : "r"(value) : "cc");
    return (int16_t)value;
#else
    return (int16_t)bird_fixed_clamp(value,relu ? 0 : -8192,8191);
#endif
}

#ifdef Z72_FIXED_FULL_FRAME
#ifdef Z72_BIRD_JOINT
#ifndef BIRD_JOINT_WEIGHTS
#define BIRD_JOINT_WEIGHTS "bird_joint_weights.h"
#endif
#include BIRD_JOINT_WEIGHTS
#endif
#ifdef BIRD_CASCADE_TRIAL
#include "bird_cascade_weights.h"
#endif
#include "bird_cascade_infer.h"
#else
#include "bird_direct_weights.h"
enum { BIRD_TILE_W=192,BIRD_TILE_H=128, BIRD_TILE_COLS=BIRD_TILE_W/4, BIRD_TILE_ROWS=BIRD_TILE_H/4,
       BIRD_TILE_CELLS=BIRD_TILE_COLS*BIRD_TILE_ROWS, BIRD_CONTEXT_CELLS=BIRD_TILE_CELLS/4 };
static _Alignas(4) int16_t bird_fixed_fine[BIRD_TILE_CELLS*16],bird_fixed_middle[BIRD_CONTEXT_CELLS*32];
static _Alignas(4) int16_t bird_fixed_deep[BIRD_CONTEXT_CELLS*32];
static _Alignas(4) int16_t bird_fixed_work0[BIRD_TILE_CELLS*16],bird_fixed_work1[BIRD_TILE_CELLS*16];

static void bird_fixed_conv_rows(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                                 const struct bird_fixed_layer *layer,int relu,unsigned first,unsigned end)
{
    unsigned stride_shift=layer->stride-1;
    unsigned ow=width>>stride_shift;
    unsigned in=layer->in,out=layer->out,k=layer->kernel;
    unsigned columns=(k*k*in+3u)&~3u;
    _Alignas(4) int16_t window[64]; /* 5 input channels × 3 × 3, padded. */
    for (unsigned y=first;y<end;++y) for (unsigned x=0;x<ow;++x) {
        unsigned sx=x*layer->stride,sy=y*layer->stride;
        int16_t *output=dst+(y*ow+x)*out;
        const int16_t *center=src+(sy*width+sx)*in;
        if (layer->depthwise) {
            const int16_t *near[9];
            unsigned slot=0;
            for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                unsigned px=sx+dx,py=sy+dy;
                near[slot++]=px<width && py<height ? src+(py*width+px)*in : 0;
            }
            for (unsigned c=0;c<out;++c) {
                int sum=layer->bias[c];
                if (sx && sx+1<width && sy && sy+1<height) {
                    for (unsigned i=0;i<9;++i)
                        sum+=near[i][c]*layer->weights[i*out+c];
                } else {
                    for (unsigned i=0;i<9;++i)
                        if (near[i]) sum+=near[i][c]*layer->weights[i*out+c];
                }
                output[c]=bird_fixed_activation((sum+2048)>>12,relu);
            }
        } else {
            if (k==3) {
                unsigned slot=0;
                for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                    unsigned px=sx+dx,py=sy+dy;
                    const int16_t *p=px<width && py<height ? src+(py*width+px)*in : 0;
                    for (unsigned c=0;c<in;++c) window[slot++]=p ? p[c] : 0;
                }
                for (;slot<columns;++slot) window[slot]=0;
                center=window;
            }
            for (unsigned c=0;c<out;c+=4) {
                int sums[4]={0};
                for (unsigned i=0;i<4 && c+i<out;++i) sums[i]=layer->bias[c+i];
                bird_dot4(center,layer->weights+c*columns,columns/4,sums);
                for (unsigned i=0;i<4 && c+i<out;++i)
                    output[c+i]=bird_fixed_activation((sums[i]+2048)>>12,relu);
            }
        }
    }
}

#endif

static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                               const struct bird_fixed_layer *layer,int relu);

static void bird_fixed_conv(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                            const struct bird_fixed_layer *layer,int relu)
{
    if (bird_fixed_parallel(src,dst,width,height,layer,relu)) return;
    bird_fixed_conv_rows(src,dst,width,height,layer,relu,0,height>>(layer->stride-1));
}

#ifndef Z72_FIXED_FULL_FRAME
static void bird_fixed_block(const int16_t *src,int16_t *dst,unsigned w,unsigned h,
                             const struct bird_fixed_layer *layers)
{
    bird_fixed_conv(src,bird_fixed_work0,w,h,layers,1);
    unsigned shift=layers->stride-1;
    bird_fixed_conv(bird_fixed_work0,dst,w>>shift,h>>shift,layers+1,1);
}

static void bird_fixed_upadd(int16_t *dest,const int16_t *src,unsigned w,unsigned h,unsigned c)
{
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        for (unsigned i=0;i<c;++i) {
            unsigned at=(y*w+x)*c+i;
            dest[at]=bird_fixed_activation(dest[at]+src[((y/2)*(w/2)+x/2)*c+i],1);
        }
}

static void bird_fixed_input(const unsigned char *frame,unsigned left,unsigned top,
                             unsigned width,unsigned height)
{
    for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
        int16_t *out=bird_fixed_work0+(y*width+x)*5;
        const unsigned char *p=frame+(top+4*y)*384+left+4*x;
        unsigned lo=255,hi=0;
        for (unsigned yy=0;yy<4;++yy) for (unsigned xx=0;xx<4;++xx) {
            unsigned v=p[yy*384+xx];
            if (v<lo) lo=v;
            if (v>hi) hi=v;
        }
        for (unsigned i=0;i<4;++i) {
            const unsigned char *q=p+(i/2)*768+(i%2)*2;
            out[i]=q[0]+q[1]+q[384]+q[385]-512;
        }
        out[4]=4*(hi-lo);
    }
}

static void bird_direct_infer(const unsigned char *frame,unsigned left,unsigned top,unsigned w,unsigned h)
{
    unsigned cw=w/2,ch=h/2;
    const struct bird_fixed_layer *l=bird_direct_layers;
    bird_fixed_input(frame,left,top,w,h);
    bird_fixed_conv(bird_fixed_work0,bird_fixed_work1,w,h,l,1);
    bird_fixed_block(bird_fixed_work1,bird_fixed_fine,w,h,l+1);
    bird_fixed_block(bird_fixed_fine,bird_fixed_middle,w,h,l+3);
    bird_fixed_block(bird_fixed_middle,bird_fixed_deep,cw,ch,l+5);
    bird_fixed_block(bird_fixed_deep,bird_fixed_middle,cw,ch,l+7);
    bird_fixed_block(bird_fixed_middle,bird_fixed_deep,cw,ch,l+9);
    bird_fixed_conv(bird_fixed_deep,bird_fixed_work0,cw,ch,l+11,1);
    bird_fixed_upadd(bird_fixed_fine,bird_fixed_work0,w,h,16);
    bird_fixed_block(bird_fixed_fine,bird_fixed_work1,w,h,l+12);
    bird_fixed_conv(bird_fixed_work1,bird_fixed_work0,w,h,l+14,0);
}
#endif
#endif
