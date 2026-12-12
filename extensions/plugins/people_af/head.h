/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_HEAD_H
#define PORTRAIT_HEAD_H
#define FACE_AF_WEIGHTS_HEADER "head_af_weights.inc"
struct face_layer;
#include <stdint.h>
static void portrait_conv(unsigned i,const struct face_layer *layer,const int16_t *source,
                          unsigned width,unsigned height,int16_t *dest);
#define FACE_AF_CONVOLVE portrait_conv
#include "face_af_inference.h"
#include "gates.inc"

#include "head_smlad.h"

static _Alignas(4) struct face_workspace head_work;

static unsigned portrait_head(const unsigned char *pixels,const struct z72_subject_af_roi *roi,
                              struct face_hit *head)
{
    if (!face_detect(&head_work,pixels,roi,head)) return 0;
    unsigned w=face_clamp(head->width/2,0,face_clamp(383-head->x,0,head->x))*2;
    unsigned h=face_clamp(head->height/2,0,face_clamp(255-head->y,0,head->y))*2;
    unsigned side=w<h ? w : h;
    head->width=w;
    head->height=h;
    return side>=2 && head->score>=portrait_gates[side<16 ? 0 : side<32 ? 1 : 2];
}
#endif
