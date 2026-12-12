/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_HEAD_EYES_H
#define PORTRAIT_HEAD_EYES_H
#include "eyes.h"
#include "head_eye_config.inc"

static unsigned portrait_head_eyes(const unsigned char *pixels,const struct face_hit *head,struct eye_pair *out)
{
    int size=face_clamp((HEAD_EYE_SCALE*head->width+4)/8,16,128);
    int y=face_clamp(head->y+(HEAD_EYE_SHIFT*head->height+6)/12,0,255);
    portrait_eyes(pixels,head->x,y,size,out);
    const struct eye_point *eyes=out->p;
    int dx=eyes[1].x-eyes[0].x,dy=eyes[1].y-eyes[0].y;
    if (dx*5<size || dx*3>2*size || dy*dy*4>dx*dx) return 0;
    int low=eyes[0].score,high=eyes[1].score;
    if (low>high) { int t=low; low=high; high=t; }
    if (low<HEAD_EYE_GATE_LOW || high<HEAD_EYE_GATE_HIGH) return 0;
    return 3;
}
#endif
