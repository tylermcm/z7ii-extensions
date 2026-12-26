/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_EYE_INFER_H
#define Z72_BIRD_EYE_INFER_H

#ifndef BIRD_EYE_WEIGHTS
#define BIRD_EYE_WEIGHTS "bird_eye_weights.h"
#endif
#include BIRD_EYE_WEIGHTS

enum { BIRD_EYE_GRID=16, BIRD_EYE_INPUT=2*BIRD_EYE_GRID };

static void bird_eye_axis(int center,int side,int extent,int positions[BIRD_EYE_INPUT])
{
    int left=bird_fixed_clamp(center-side/2,0,extent-side);
    for (unsigned i=0;i<BIRD_EYE_INPUT;++i)
        positions[i]=left+((2*(int)i+1)*side>>6);
}

static void bird_eye_locate(const unsigned char *frame,int x,int y,int head_side,int pick[3])
{
    int xs[BIRD_EYE_INPUT],ys[BIRD_EYE_INPUT];
    int side=bird_fixed_clamp(head_side+8,20,52);
    bird_eye_axis(x,side,BIRD_FRAME_W,xs);
    bird_eye_axis(y,side,BIRD_FRAME_H,ys);
    /* The subject worker has finished head inference before reusing the buffers. */
    int16_t *input=bird_cascade_fine,*output=bird_cascade_scratch;
    for (unsigned row=0;row<BIRD_EYE_GRID;++row) {
        const unsigned char *top=frame+ys[2*row]*BIRD_FRAME_W;
        const unsigned char *bottom=frame+ys[2*row+1]*BIRD_FRAME_W;
        for (unsigned col=0;col<BIRD_EYE_GRID;++col) {
            *input++=4*((int)top[xs[2*col]]-128);
            *input++=4*((int)top[xs[2*col+1]]-128);
            *input++=4*((int)bottom[xs[2*col]]-128);
            *input++=4*((int)bottom[xs[2*col+1]]-128);
        }
    }
    unsigned layers=sizeof(bird_eye_layers)/sizeof(bird_eye_layers[0]);
    input=bird_cascade_fine;
    for (unsigned i=0;i<layers;++i) {
        bird_fixed_conv_rows(input,output,BIRD_EYE_GRID,BIRD_EYE_GRID,
                             &bird_eye_layers[i],i+1<layers,0,BIRD_EYE_GRID);
        int16_t *previous=input;
        input=output;
        output=previous;
    }
    unsigned best=0;
    for (unsigned i=1;i<BIRD_EYE_GRID*BIRD_EYE_GRID;++i)
        if (input[i]>input[best]) best=i;
    pick[0]=xs[2*(best%BIRD_EYE_GRID)+1];
    pick[1]=ys[2*(best/BIRD_EYE_GRID)+1];
    pick[2]=input[best];
}

#endif
