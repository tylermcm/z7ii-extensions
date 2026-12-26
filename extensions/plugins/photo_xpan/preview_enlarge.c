/* SPDX-License-Identifier: MIT */
/* The teleconverter keeps the shape of the picture. Enlarging its part to the
 * full preview leaves the sizes in the file as the camera expects them, so
 * playback needs no larger magnification than usual. */
#include "preview_enlarge.h"

typedef uint32_t u32;
typedef uint8_t u8;
typedef u32 __attribute__((may_alias)) word;

/* Where the crop starts and how far to move for each pixel, in 1/65536. */
struct axis { u32 first,step; };

static __attribute__((target("hwdiv"))) struct axis axis(u32 skipped,u32 kept,u32 whole,u32 pixels)
{
    const u32 step=(kept<<16)/whole;
    return (struct axis){skipped*((pixels<<16)/whole)+step/2u-0x8000u,step};
}

static inline u8 between(u32 a,u32 b,u32 weight) { return (u8)((a*256u+(b-a)*weight+128u)>>8); }

static void widen(u8 *out,const u8 *in,u32 width,struct axis x,u32 pair)
{
    u32 at=x.first;
    if (pair==1) {
        for (u8 *end=out+width;out!=end;++out,at+=x.step) {
            const u8 *p=in+(at>>16);
            *out=between(p[0],p[1],(at>>8)&255u);
        }
        return;
    }
    for (u8 *end=out+width;out!=end;out+=2,at+=x.step) {
        const u8 *p=in+(at>>16)*2u;
        const u32 weight=(at>>8)&255u;
        out[0]=between(p[0],p[2],weight);
        out[1]=between(p[1],p[3],weight);
    }
}

/* Four pixels at a time: image memory is slow to reach byte by byte. */
static void mix(word *out,const word *a,const word *b,u32 width,u32 weight)
{
    enum { EVEN=0x00ff00ff, HALVES=0x00800080 };
    const u32 rest=256u-weight;
    for (u32 i=0;i<width/4u;++i) {
        const u32 even=((a[i]&EVEN)*rest+(b[i]&EVEN)*weight+HALVES)>>8;
        const u32 odd=((a[i]>>8)&EVEN)*rest+((b[i]>>8)&EVEN)*weight+HALVES;
        out[i]=(even&EVEN)|(odd&~(u32)EVEN);
    }
}

void z72_preview_enlarge(const struct z72_enlarge_plane *plane,const struct z72_crop_source *source,
                         const struct z72_aspect_crop *crop,uint32_t pair,uint8_t *lines)
{
    const u32 width=plane->width;
    const struct axis x=axis(crop->left,crop->width,source->width,pair==1 ? width : width/2u);
    const struct axis y=axis(crop->top,crop->height,source->height,plane->rows);
    const u8 *picture=plane->copy+plane->top*width;
    u8 *row=plane->pixels+plane->top*plane->pitch;
    /* Most output rows need the same two rows again. */
    u32 held[2]={~0u,~0u},at=y.first;
    for (u32 left=plane->rows;left;--left,at+=y.step,row+=plane->pitch) {
        const u32 above=at>>16;
        for (u32 n=above;n<above+2u;++n) {
            if (held[n&1u]==n) continue;
            widen(lines+(n&1u)*width,picture+n*width,width,x,pair);
            held[n&1u]=n;
        }
        mix((word *)(void *)row,(const word *)(const void *)(lines+(above&1u)*width),
            (const word *)(const void *)(lines+(~above&1u)*width),width,(at>>8)&255u);
    }
}
