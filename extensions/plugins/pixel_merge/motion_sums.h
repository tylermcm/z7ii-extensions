/* SPDX-License-Identifier: MIT */
/* How much the green samples of a pixel differ between the frames. See motion.h. */
#ifndef Z72_PIXEL_MERGE_MOTION_SUMS_H
#define Z72_PIXEL_MERGE_MOTION_SUMS_H

#include "legacy_accumulate.h"

enum { MERGE_MOTION_LIMIT=4095 };    /* the sums of 128 squares stay below 2^32 */

/* One strip, seen by one core. The columns are 4 and 16 raw pixels wide. */
struct merge_motion_sums {
    _Alignas(64) unsigned fine[2][NX_IMAGE_WIDTH/4];
    unsigned even[NX_IMAGE_WIDTH/16];
};

static inline int merge_motion_clip(int d)
{
#if defined(__arm__) && defined(__ARM_FEATURE_DSP)
    __asm__("ssat %0, #13, %1" : "=r"(d) : "r"(d) : "cc");
    return d;
#else
    return d>MERGE_MOTION_LIMIT ? MERGE_MOTION_LIMIT : d< -MERGE_MOTION_LIMIT-1 ? -MERGE_MOTION_LIMIT-1 : d;
#endif
}

static inline unsigned merge_motion_square(int d)
{
    d=merge_motion_clip(d);
    return (unsigned)(d*d);
}

/* The second cycle of an 8/32-shot set compares its last green with the three before it, because
 * the band only holds their sum. Its square has 1.5 times the noise of a plain difference. */
static inline int merge_motion_later(unsigned sum,unsigned sample)
{
    return ((int)sum-3*(int)sample)>>1;
}

/* The second green sample of every pixel in this cycle, before merge_accumulate_rows adds it.
 * The first row is counted from the start of the strip. */
static inline void merge_motion_frame(struct merge_motion_sums *sums,const unsigned short *band,
                                      const unsigned short *pixels,const struct merge_alignment *plan,
                                      unsigned scale,unsigned first,unsigned rows,int later)
{
    unsigned step=3*scale,stride=NX_IMAGE_WIDTH*step;
    for (unsigned y=0;y<rows;++y) {
        /* Green comes first in the rows where exactly one of the two phases is odd. */
        unsigned second=((y+(unsigned)plan->y)^(unsigned)plan->x^1u)&1u;
        const unsigned short *row=pixels+y*NX_RAW_WIDTH+NX_IMAGE_LEFT+plan->x+second;
        const unsigned short *old=band+(y*scale+plan->suby)*stride+3*plan->subx+second*step+1;
        unsigned *fine=sums->fine[(first+y)>>2],*even=sums->even;
        /* merge_quad_row reverses its frames in these rows. Clipping must see the same sign. */
        const int reverse=-(int)((first+y+plan->suby)&1u);
        for (unsigned x=0;x<NX_IMAGE_WIDTH;x+=16) {
            int total=0;
            for (unsigned i=0;i<4;++i,row+=4,old+=4*step) {
                int a,b;
                if (later) {
                    a=merge_motion_later(old[0],row[0]);
                    b=merge_motion_later(old[2*step],row[2]);
                } else {
                    a=(((int)old[0]-(int)row[0])^reverse)-reverse;
                    b=(((int)old[2*step]-(int)row[2])^reverse)-reverse;
                }
                *fine++ +=merge_motion_square(a)+merge_motion_square(b);
                total+=a+b;
            }
            *even++ +=merge_motion_square(total);
        }
    }
}

/* The frames that bring the second green sample of their cycle, and the later cycle. */
static inline int merge_motion_second(unsigned frame) { return (frame&2u)!=0; }
static inline int merge_motion_cycle(unsigned frame,unsigned scale) { return frame>=4*scale*scale; }

#endif
