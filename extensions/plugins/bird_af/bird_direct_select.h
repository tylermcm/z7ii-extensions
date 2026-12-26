/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_DIRECT_SELECT_H
#define Z72_BIRD_DIRECT_SELECT_H

struct bird_direct_pick { int x,y,side,score; };

static int bird_direct_offset(int logit)
{
    /* Rounded sigmoid times four. Thresholds are logits in Q9. */
    return logit>=996 ? 4 : logit>=262 ? 3 : logit>=-262 ? 2 : logit>=-996 ? 1 : 0;
}

static inline int bird_direct_size(int log_size)
{
    static const uint8_t values[]={4,5,7,8,11,14,18,23,30,38,49,63,80,103};
    unsigned phase=(unsigned)bird_fixed_clamp(log_size,0,1663);
    unsigned i=phase>>7,r=phase&127u;
    return (values[i]*(128u-r)+values[i+1]*r+64u)>>7;
}

#ifndef Z72_FIXED_FULL_FRAME
static struct bird_direct_pick bird_direct_select(unsigned left,unsigned top,unsigned right,unsigned bottom,
    unsigned ox,unsigned oy,unsigned width,unsigned height)
{
    struct bird_direct_pick pick={0,0,0,-32768};
    for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x) {
        const int16_t *p=bird_fixed_work0+4*(y*width+x);
        if (p[0]<=pick.score) continue;
        unsigned px=ox+4*x+bird_direct_offset(p[1]),py=oy+4*y+bird_direct_offset(p[2]);
        if (px<left || px>=right || py<top || py>=bottom) continue;
        pick=(struct bird_direct_pick){px,py,bird_direct_size(p[3]),p[0]};
    }
    return pick;
}
#endif
#endif
