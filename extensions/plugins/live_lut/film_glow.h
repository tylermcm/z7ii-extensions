/* SPDX-License-Identifier: MIT */
#ifndef Z72_FILM_GLOW_H
#define Z72_FILM_GLOW_H

#include "glow_settings.h"

/* The JPEG owner keeps both planes private for the duration of the pass. */
enum { GLOW_STEP=32, GLOW_COLUMNS=(8256+GLOW_STEP-1)/GLOW_STEP+1,
       GLOW_ROWS=(5504+GLOW_STEP-1)/GLOW_STEP+1 };
struct film_glow {
    unsigned char bright[GLOW_ROWS*GLOW_COLUMNS],blur[GLOW_ROWS*GLOW_COLUMNS];
};

static inline unsigned glow_limit(int at,unsigned size)
{
    return at<0 ? 0 : (unsigned)at<size ? (unsigned)at : size-1;
}

static inline unsigned glow_blur(unsigned a,unsigned b,unsigned c,unsigned d,unsigned e)
{
    return (a+4*b+6*c+4*d+e+8)>>4;
}

static inline void film_glow_blur(struct film_glow *field,unsigned columns,unsigned rows)
{
    for(unsigned y=0;y<rows;++y) {
        const unsigned char *in=field->bright+y*columns;
        for(unsigned x=0;x<columns;++x)
            field->blur[y*columns+x]=glow_blur(in[glow_limit((int)x-2,columns)],
                in[glow_limit((int)x-1,columns)],in[x],in[glow_limit(x+1,columns)],
                in[glow_limit(x+2,columns)]);
    }
    for(unsigned y=0;y<rows;++y) {
        const unsigned char *a=field->blur+glow_limit((int)y-2,rows)*columns;
        const unsigned char *b=field->blur+glow_limit((int)y-1,rows)*columns;
        const unsigned char *c=field->blur+y*columns;
        const unsigned char *d=field->blur+glow_limit(y+1,rows)*columns;
        const unsigned char *e=field->blur+glow_limit(y+2,rows)*columns;
        for(unsigned x=0;x<columns;++x) field->bright[y*columns+x]=glow_blur(a[x],b[x],c[x],d[x],e[x]);
    }
}

static inline void film_glow_row(unsigned char *pixels,unsigned width,unsigned fraction,
                                 const unsigned char *above,const unsigned char *below)
{
    unsigned left=above[0]*(GLOW_STEP-fraction)+below[0]*fraction;
    for(unsigned x=0;x<width;x+=GLOW_STEP) {
        ++above;
        ++below;
        unsigned right=*above*(GLOW_STEP-fraction)+*below*fraction;
        if(left || right) {
            unsigned count=width-x<GLOW_STEP ? width-x : GLOW_STEP;
            unsigned weight=left*GLOW_STEP+512;
            int slope=(int)right-(int)left;
            for(unsigned i=0;i<count;++i,weight+=slope) {
                unsigned y=pixels[x+i];
                pixels[x+i]=y+(((255u-y)*(weight>>10)+256u)>>9);
            }
        }
        left=right;
    }
}

typedef void (*glow_cache_op)(const volatile void *,unsigned);
typedef void (*glow_copy_op)(unsigned char *,const unsigned char *,unsigned);

static void film_glow_apply(struct film_glow *field,unsigned char *pixels,unsigned width,unsigned height,
                            unsigned pitch,int cached,struct glow_settings settings,
                            unsigned char *scratch,glow_copy_op copy,
                            glow_cache_op invalidate,glow_cache_op clean)
{
    unsigned columns=(width+GLOW_STEP-1)/GLOW_STEP+1,rows=(height+GLOW_STEP-1)/GLOW_STEP+1;
    if(!settings.mode || !width || !height || columns>GLOW_COLUMNS || rows>GLOW_ROWS || pitch<width) return;
    int threshold=settings.mode==GLOW_WHITE ? 128 : 180;
    unsigned highlights=0;
    for(unsigned y=0;y<rows;++y) {
        const unsigned char *sample[4];
        for(unsigned i=0;i<4;++i) {
            sample[i]=pixels+glow_limit((int)y*GLOW_STEP+(int)i*8-12,height)*pitch;
            if(cached) invalidate(sample[i],width);
        }
        for(unsigned x=0;x<columns;++x) {
            unsigned sum=0;
            for(unsigned i=0;i<4;++i) {
                unsigned at=glow_limit((int)x*GLOW_STEP+(int)i*8-12,width);
                for(unsigned j=0;j<4;++j) {
                    int value=sample[j][at]-threshold;
                    if(value>0) sum+=value;
                }
            }
            unsigned value=((sum+8)>>4)*settings.strength;
            value=(value+1)>>1;
            field->bright[y*columns+x]=value;
            highlights|=value;
        }
    }
    if(!highlights) return;
    film_glow_blur(field,columns,rows);
    if(settings.mode==GLOW_WHITE) film_glow_blur(field,columns,rows);
    for(unsigned band=0;band+1<rows;++band) {
        const unsigned char *above=field->bright+band*columns,*below=above+columns;
        unsigned first=0,last=columns-1;
        while(first<last && !(above[first]|above[first+1]|below[first]|below[first+1])) ++first;
        if(first==last) continue;
        while(!(above[last-1]|above[last]|below[last-1]|below[last])) --last;
        unsigned x=first*GLOW_STEP,end=last*GLOW_STEP;
        unsigned span=(end<width ? end : width)-x;
        for(unsigned y=band*GLOW_STEP;y<height && y<(band+1)*GLOW_STEP;++y) {
            unsigned char *destination=pixels+y*pitch+x;
            if(cached) invalidate(destination,span);
            unsigned char *row=cached==1 ? destination : scratch;
            if(row!=destination) copy(row,destination,span);
            film_glow_row(row,span,y&(GLOW_STEP-1),above+first,below+first);
            if(row!=destination) copy(destination,row,span);
            if(cached) clean(destination,span);
        }
    }
}
#endif
