/* SPDX-License-Identifier: MIT */
/* SPDX-License-Identifier: MIT */
#ifndef PORTRAIT_FPN_H
#define PORTRAIT_FPN_H
#include "fpn.inc"

enum { FPN_OFFSET=26*18*24, FPN_CELLS=50*34, FPN_FUSE=5, FPN_SMOOTH=6 };
_Static_assert(FPN_OFFSET+FPN_CELLS*12<=sizeof(joint_workspace.even)/2,"skip tensor capacity");
_Static_assert(FPN_OFFSET+FPN_CELLS*FPN_WIDTH<=sizeof(joint_workspace.even)/2,"fine tensor capacity");
_Static_assert(FPN_CELLS*FPN_WIDTH<=sizeof(joint_workspace.odd),"fusion tensor capacity");

/* Lifetimes: the first even layer has been consumed at the end of layer 1.
 * Layer 2 and layer 4 use only the leading 26x18x24 elements. */
static void fpn_save(void)
{
    for (unsigned i=0;i<FPN_CELLS*12;++i)
        joint_workspace.even[FPN_OFFSET+i]=joint_workspace.odd[i];
}

static void fpn_border(void)
{
    unsigned char *p=(unsigned char *)joint_workspace.odd;
    for (unsigned i=0;i<50*FPN_WIDTH;++i) p[i]=p[33*50*FPN_WIDTH+i]=0;
    for (unsigned y=1;y<=32;++y)
        for (unsigned k=0;k<FPN_WIDTH;++k) p[y*50*FPN_WIDTH+k]=p[(y*50+49)*FPN_WIDTH+k]=0;
}

static __attribute__((noinline)) void fpn_row(unsigned layer,unsigned y)
{
    unsigned char *fusion=(unsigned char *)joint_workspace.odd;
    int16_t *fine=joint_workspace.even+FPN_OFFSET;
    if (layer==FPN_FUSE) {
        for (unsigned x=0;x<48;++x) {
            unsigned at=(y+1)*50+x+1;
            unsigned phase=(y&1)*2+(x&1);
            const int16_t *a=fine+at*12;
            const int16_t *b=joint_workspace.even+((y/2+1)*26+x/2+1)*24;
            for (unsigned k=0;k<FPN_WIDTH;k+=4) {
                unsigned t=phase*FPN_WIDTH+k;
                int u[4],v[4];
                for (unsigned j=0;j<4;++j) {
                    u[j]=lat_b[k+j]+(1<<(LAT_Q-1));
                    v[j]=top_b[t+j]+(1<<(TOP_Q-1));
                }
                bird_dot4(a,lat_w+k*12,3,u);
                bird_dot4(b,top_w+t*24,6,v);
                for (unsigned j=0;j<4;++j)
                    fusion[at*FPN_WIDTH+k+j]=face_clamp((u[j]>>LAT_Q)+(v[j]>>TOP_Q),0,255);
            }
        }
    } else {
        /* A barrier between these two row passes releases the lateral input. */
        for (unsigned x=0;x<48;++x) {
            const unsigned char *src=fusion+(y*50+x)*FPN_WIDTH;
            int16_t *dst=fine+((y+1)*50+x+1)*FPN_WIDTH;
            for (unsigned k=0;k<FPN_WIDTH;++k) {
                int sum=dw_b[k]+(1<<(DW_Q-1));
                for (unsigned j=0;j<9;++j)
                    sum+=src[(j/3*50+j%3)*FPN_WIDTH+k]*dw_w[j*FPN_WIDTH+k];
                dst[k]=face_clamp(sum>>DW_Q,0,255);
            }
        }
    }
}

static int fpn_pick(const struct z72_subject_af_roi *roi,unsigned off,struct face_hit *box)
{
    int peak=-0x7fffffff;
    const int16_t *best=0;
    int bx=0,by=0;
    const int *g=off ? fine_face : fine_head;
    int floor=g[0]<g[1] ? g[0] : g[1];
    for (unsigned y=0;y<32;++y) {
        const int16_t *p=joint_workspace.even+FPN_OFFSET+((y+1)*50+1)*FPN_WIDTH;
        for (unsigned x=0;x<48;++x,p+=FPN_WIDTH) {
            int s=face_output(&fine_layer,p,off);
            if (s<=peak || s<floor) continue;
            int cx=face_clamp((int)x*8+4+(face_clamp(face_output(&fine_layer,p,off+1),-128,128)>>5),0,383);
            int cy=face_clamp((int)y*8+4+(face_clamp(face_output(&fine_layer,p,off+2),-128,128)>>5),0,255);
            if (!z72_subject_af_contains(roi,cx,cy)) continue;
            best=p; peak=s; bx=cx; by=cy;
        }
    }
    if (!best) return 0;
    unsigned a=face_clamp(face_output(&fine_layer,best,off+3),0,256);
    unsigned b=face_clamp(face_output(&fine_layer,best,off+4),0,256);
    unsigned w=2*face_clamp((a*a*384)>>17,0,face_clamp(383-bx,0,bx));
    unsigned h=2*face_clamp((b*b*256)>>17,0,face_clamp(255-by,0,by));
    if (w<16 || w>64 || h<8 || h>96 || peak<g[w>=32 && h>=32]) return 0;
    *box=(struct face_hit){bx,by,w,h,peak};
    return 1;
}
#endif
