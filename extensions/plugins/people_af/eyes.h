/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_EYES_H
#define PORTRAIT_EYES_H
#include "head.h"
#include "subject_af_types.h"
#include "eyes.inc"

struct eye_point { int x,y,score; };
struct eye_pair { struct eye_point p[2]; };
static int16_t eye_even[18*14*6],eye_odd[10*8*16];

static int eye_floor(int n,int d)
{
    return n<0 ? -(int)z72_subject_af_div(-n+d-1,d) : (int)z72_subject_af_div(n,d);
}

static int eye_dot(const int16_t *cell,unsigned c)
{
    const struct face_layer *l=&eye_layers[5];
    int sum=l->bias[c]+(1<<(l->shift-1));
    for (unsigned k=0;k<16;++k) sum+=cell[k]*l->weights[16*c+k];
    return sum>>l->shift;
}

static int eye_coord(int center,int size,unsigned cell,int offset,int high)
{
    int q=(int)cell*256+128+face_clamp(offset,-128,128)-1024;
    return face_clamp(center+eye_floor(q*size+832,1664),0,high);
}

static void eye_pass(const unsigned char *pixels,int cx,int cy,int side,struct eye_pair *out,int mirror)
{
    int shift[32];
    for (int i=0;i<32;++i) shift[i]=eye_floor((2*i-31)*side+26,52);
    face_zero_border(eye_odd,32,24,1);
    for (unsigned y=0;y<24;++y) {
        const unsigned char *row=pixels+384*face_clamp(cy+shift[y],0,255);
        for (unsigned x=0;x<32;++x)
            eye_odd[(y+1)*34+x+1]=row[face_clamp(cx+shift[mirror ? 31-x : x],0,383)]-128;
    }
    unsigned w=32,h=24;
    for (unsigned i=0;i<5;++i) {
        const struct face_layer *l=&eye_layers[i];
        unsigned stride_shift=l->stride==2;
        int16_t *dest=i%2 ? eye_odd : eye_even;
        face_zero_border(dest,w>>stride_shift,h>>stride_shift,l->outputs);
        face_convolve(l,i%2 ? eye_even : eye_odd,w,h,dest);
        w>>=stride_shift;
        h>>=stride_shift;
    }
    for (unsigned i=0;i<2;++i) {
        int peak=-0x7fffffff;
        unsigned pos=0;
        for (unsigned j=0;j<48;++j) {
            const int16_t *v=eye_even+((j/8+1)*10+j%8+1)*16;
            int score=eye_dot(v,i);
            if (score>peak) { peak=score; pos=j; }
        }
        const int16_t *best=eye_even+((pos/8+1)*10+pos%8+1)*16;
        out->p[i]=(struct eye_point){eye_coord(cx,side,pos%8,eye_dot(best,2+2*i),383),
                                     eye_coord(cy,side,pos/8,eye_dot(best,3+2*i),255),peak};
    }
}

static void portrait_eyes(const unsigned char *pixels,int cx,int cy,int side,struct eye_pair *out)
{
    eye_pass(pixels,cx,cy,side,out,0);
}

/* Check a lone peak or a weak pair against a reflected crop. Matching
 * landmarks must agree within 1/13 of the crop width (169 = 13 squared). */
static unsigned portrait_confirm(const unsigned char *pixels,int cx,int cy,int side,const struct eye_pair *out,unsigned mask)
{
    unsigned i=out->p[1].score>out->p[0].score;
    const struct eye_point *p=&out->p[i];
    if (mask && p->score>=128) return mask;
    if (!mask && (p->score<144 || p->score-out->p[1-i].score<192)) return 0;
    struct eye_pair mirror;
    eye_pass(pixels,cx,cy,side,&mirror,1);
    if (mask) {
        for (unsigned j=0;j<2;++j) {
            const struct eye_point *a=&out->p[j],*b=&mirror.p[1-j];
            int dx=a->x+b->x-2*cx,dy=a->y-b->y;
            if (b->score<48 || 169*(dx*dx+dy*dy)>side*side) return 0;
        }
        return mask;
    }
    const struct eye_point *q=&mirror.p[1-i];
    if (q->score<80 || q->score<=mirror.p[i].score) return 0;
    int dx=p->x+q->x-2*cx,dy=p->y-q->y;
    return 169*(dx*dx+dy*dy)<=side*side ? 1u<<i : 0;
}

/* Do not replace native eyes. Require two confident, separated landmarks.
 * With one stock eye the network must agree about its position first. */
static unsigned portrait_add(const struct eye_pair *pair,int side,int known_x,int known_y)
{
    const struct eye_point *p=pair->p;
    int dx=p[1].x-p[0].x,dy=p[1].y-p[0].y;
    if (p[0].score<EYE_LOGIT_THRESHOLD || p[1].score<EYE_LOGIT_THRESHOLD ||
        dx*5<side || dx*3>2*side || dy*dy*4>dx*dx) return 0;
    if (known_x<0) return 3;
    for (unsigned i=0;i<2;++i) {
        int x=known_x-p[i].x,y=known_y-p[i].y;
        if (16*(x*x+y*y)<=dx*dx+dy*dy) return 1u<<(1-i);
    }
    return 0;
}
#endif
