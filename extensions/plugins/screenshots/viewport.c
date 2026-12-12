/* SPDX-License-Identifier: MIT
 * C 1.70 frame descriptor and Y/UV conversion adapted from tylermcm's
 * Z 7II screenshot contribution. Conversion runs on the screenshot worker. */
#include "screenshots.h"
#include "display_state.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define HALF(a) (*(volatile unsigned short *)(a))

static int view_span(u32 address,u32 bytes)
{
    const u32 page_table=0xb2b74000u;
    if (!bytes || address<0x40000000u || address>0xffffffffu-bytes) return 0;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        u32 entry=WORD(page_table+4*page)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return 1;
}

int screenshots_frame_info(u32 route,u32 frame,struct shot_frame *info)
{
    u32 root=route==0 ? 0xb1d697dcu : 0xb1d6ad3cu;
    if (frame<root+0xf8 || frame>=root+0x538 || (frame-root-0xf8)%0x88u) return 0;
    u32 type=WORD(frame),format=HALF(frame+4);
    if (type>1 || format!=2) return 0;
    *info=(struct shot_frame){
        .source=frame,.token=WORD(frame+0x6c),.release=WORD(frame+0x84),
        .format=format,.type=type,.pitch=HALF(frame+6),.rows=HALF(frame+0xc),
        .width=type ? HALF(frame+0xe) : HALF(frame+0xa),
        .height=type ? HALF(frame+0x10) : HALF(frame+0xc),
        .left=type ? HALF(frame+0x12) : 0,.top=type ? HALF(frame+0x14) : 0,
        .y=WORD(frame+(type ? 0x18 : 0x20)),.uv=WORD(frame+(type ? 0x1c : 0x24)),
        .x=HALF(frame+0x70),.top_edge=HALF(frame+0x72),
        .right=HALF(frame+0x74),.bottom=HALF(frame+0x76)
    };
    u32 pitch=info->pitch,rows=info->rows;
    if (!info->width || !info->height || !pitch || pitch>4096 || (pitch&1u) ||
        !rows || rows>4096 || (rows&1u) || info->left+info->width>pitch ||
        info->top+info->height>rows || info->x>=info->right || info->top_edge>=info->bottom ||
        info->right>8192 || info->bottom>8192) return 0;
    u32 ybytes=pitch*rows,uvbytes=ybytes/2;
    if (ybytes+uvbytes>SHOT_FRAME_CAPACITY) return 0;
    if (info->uv<=info->y || info->uv-info->y<ybytes ||
        !view_span(info->y,ybytes) || !view_span(info->uv,uvbytes)) return 0;
    return 1;
}

static u32 coordinate(u32 position,u32 start,u32 end,u32 size,u32 origin)
{
    if (position<start || position>=end) return 0xffffu;
    u32 numerator=(position-start)*size,denominator=end-start,quotient=0;
    for (u32 bit=1u<<12;bit;bit>>=1)
        if ((quotient|bit)*denominator<=numerator) quotient|=bit;
    return origin+quotient;
}

static unsigned clip(int value)
{
    return value<0 ? 0u : value>255 ? 255u : (unsigned)value;
}

int screenshots_compose(unsigned char *gui,u32 width,u32 height,
                        const struct shot_frame *info,const unsigned char *planes)
{
    u32 out_width=info ? SHOT_WIDTH : width,out_height=info ? SHOT_HEIGHT : height;
    unsigned short columns[SHOT_WIDTH];
    const unsigned char *uv=0;
    if (info) {
        for (u32 x=0;x<SHOT_WIDTH;++x)
            columns[x]=coordinate(x*info->right/SHOT_WIDTH,info->x,info->right,info->width,info->left);
        uv=planes+info->pitch*info->rows;
    }
    /* The snapshot is at least as large as the output. Forward resampling
     * reads each source pixel before writing it or an earlier pixel. */
    for (u32 y=0;y<out_height;++y) {
        if (!(y&31u) && !screenshots_can_write(!info)) return 0;
        u32 sy=0xffffu;
        if (info)
            sy=coordinate(y*info->bottom/SHOT_HEIGHT,info->top_edge,info->bottom,info->height,info->top);
        u32 source_y=info ? y*height/SHOT_HEIGHT : y;
        for (u32 x=0;x<out_width;++x) {
            u32 source_x=info ? x*width/SHOT_WIDTH : x;
            const unsigned char *source=gui+4*(source_y*width+source_x);
            unsigned char *out=gui+4*(y*out_width+x);
            unsigned red=0,green=0,blue=0;
            if (info && sy!=0xffffu && columns[x]!=0xffffu) {
                u32 sx=columns[x];
                int luma=(int)planes[sy*info->pitch+sx]-16;
                if (luma<0) luma=0;
                const unsigned char *chroma=uv+(sy/2)*info->pitch+(sx&~1u);
                int u=(int)chroma[0]-128,v=(int)chroma[1]-128;
                red=clip((298*luma+409*v+128)>>8);
                green=clip((298*luma-100*u-208*v+128)>>8);
                blue=clip((298*luma+516*u+128)>>8);
            }
            unsigned alpha=source[3],background=255-alpha;
            out[0]=(source[0]*alpha+red*background+127)/255;
            out[1]=(source[1]*alpha+green*background+127)/255;
            out[2]=(source[2]*alpha+blue*background+127)/255;
            out[3]=255;
        }
    }
    return 1;
}
