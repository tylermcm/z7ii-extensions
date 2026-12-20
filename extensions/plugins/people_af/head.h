/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_JOINT_DETECT_H
#define PORTRAIT_JOINT_DETECT_H
#include "subject_af_peer.h"
#include "face_af_inference.h"
#include "head_smlad.h"
#include "gates.inc"

enum { PORTRAIT_TAG=0x31524650u, PORTRAIT_HEAD=1, PORTRAIT_FACE, PORTRAIT_FACE_CHECK };

static _Alignas(64) struct face_workspace joint_workspace;
#include "fpn.h"
#if defined(Z72_SUBJECT_AF_SLAVE) && defined(Z72_BIRD_S4)
#include "joint/parallel.h"
#endif

static int joint_encode(const unsigned char *pixels)
{
    struct face_workspace *work=&joint_workspace;
    unsigned w=FACE_NET_WIDTH,h=FACE_NET_HEIGHT;
    face_zero_border(work->odd,w,h,1);
    for (unsigned y=0;y<h;++y) {
        const unsigned char *p=pixels+2*y*FACE_IMAGE_WIDTH;
        int16_t *out=work->odd+(y+1)*(w+2)+1;
        for (unsigned x=0;x<w;++x,p+=2)
            out[x]=((p[0]+p[1]+p[FACE_IMAGE_WIDTH]+p[FACE_IMAGE_WIDTH+1]+2)>>2)-128;
    }
    for (unsigned i=0;i<5;++i) {
        const struct face_layer *l=&face_layers[i];
        const int16_t *src=i%2 ? work->even : work->odd;
        int16_t *dst=i%2 ? work->odd : work->even;
        unsigned shift=l->stride-1;
        face_zero_border(dst,w>>shift,h>>shift,l->outputs);
#if defined(Z72_SUBJECT_AF_SLAVE) && defined(Z72_BIRD_S4)
        if (!joint_layer(i,src,w,h,dst)) return 0;
#else
        portrait_conv(i,l,src,w,h,dst);
#endif
        if (i==1) fpn_save();
        w>>=shift;
        h>>=shift;
    }
    fpn_border();
    for (unsigned i=FPN_FUSE;i<=FPN_SMOOTH;++i) {
#if defined(Z72_SUBJECT_AF_SLAVE) && defined(Z72_BIRD_S4)
        if (!joint_layer(i,0,48,32,0)) return 0;
#else
        for (unsigned y=0;y<32;++y) fpn_row(i,y);
#endif
    }
    return 1;
}

/* A single padded 24x16 tensor feeds both groups of five INT8 output filters. */
static int coarse_pick(const struct z72_subject_af_roi *roi,unsigned offset,
                      const int gates[3],struct face_hit *box)
{
    const struct face_layer *out=&face_layers[5];
    int peak=-0x7fffffff;
    const int16_t *best=0;
    unsigned bx=0,by=0;
    for (unsigned y=0;y<16;++y) {
        const int16_t *p=joint_workspace.even+((y+1)*26+1)*out->inputs;
        for (unsigned x=0;x<24;++x,p+=out->inputs) {
            int score=face_output(out,p,offset);
            if (score<=peak || score<FACE_LOGIT_THRESHOLD) continue;
            unsigned cx=face_center(out,p,offset+1,x,384),cy=face_center(out,p,offset+2,y,256);
            if (!z72_subject_af_contains(roi,cx,cy)) continue;
            best=p; bx=cx; by=cy; peak=score;
        }
    }
    if (!best) return 0;
    unsigned a=face_clamp(face_output(out,best,offset+3),0,256);
    unsigned b=face_clamp(face_output(out,best,offset+4),0,256);
    unsigned w=2*face_clamp((a*a*384)>>17,0,face_clamp(383-bx,0,bx));
    unsigned h=2*face_clamp((b*b*256)>>17,0,face_clamp(255-by,0,by));
    unsigned side=w<h ? w : h;
    *box=(struct face_hit){bx,by,w,h,peak};
    return side>=2 && peak>=gates[side<16 ? 0 : side<32 ? 1 : 2];
}

static int joint_usable(const struct face_hit *box)
{
    return box->width>=16 && box->width<=128 && box->height>=2 && box->height<=192;
}

static int joint_pick(const struct z72_subject_af_roi *roi,unsigned off,
                      const int gates[3],struct face_hit *box)
{
    if (coarse_pick(roi,off,gates,box) && joint_usable(box)) return 1;
    return fpn_pick(roi,off,box);
}

static unsigned joint_select(const struct face_hit *head,const struct face_hit *face,struct face_hit *box)
{
    if (head && joint_usable(head)) {
        *box=*head;
        return PORTRAIT_HEAD;
    }
    if (face && joint_usable(face)) {
        *box=*face;
        return face->score>=64 ? PORTRAIT_FACE : PORTRAIT_FACE_CHECK;
    }
    return 0;
}

static unsigned joint_detect(const unsigned char *pixels,const struct z72_subject_af_roi *roi,struct face_hit *box)
{
    if (!joint_encode(pixels)) return 0;
    struct face_hit head,face;
    int h=joint_pick(roi,0,head_gates,&head);
    int f=joint_pick(roi,5,face_gates,&face);
    return joint_select(h ? &head : 0,f ? &face : 0,box);
}
#endif
