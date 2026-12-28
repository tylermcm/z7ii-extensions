/* SPDX-License-Identifier: MIT */
#include "screenshots.h"
#include "display_state.h"
#include "../digital_teleconverter/live_zoom.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { BG_NV16=0, BG_NV12=4, UI_A4=5, UI_A8=6, OUTSIDE=0xffff };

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

/* The frame is copied before the display enlarges it for the digital
 * teleconverter. Keep only the part that fills the display then. */
static __attribute__((target("hwdiv"))) void follow_teleconverter(u32 route,struct shot_frame *info)
{
    const struct zoom_plan *zoom=tele_zoom_boxes(route==0 ? (u32)Z72_LCD_OUTPUT : (u32)Z72_EVF_OUTPUT);
    if (!zoom || zoom->scale<=ZOOM_UNIT || zoom->x>0 || zoom->y>0) return;
    u32 width=info->width*ZOOM_UNIT/zoom->scale,height=info->height*ZOOM_UNIT/zoom->scale;
    u32 left=info->width*(u32)-zoom->x/zoom->scale,top=info->height*(u32)-zoom->y/zoom->scale;
    if (!width || !height || left+width>info->width || top+height>info->height) return;
    info->left+=left;
    info->top+=top;
    info->width=width;
    info->height=height;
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
    if (ybytes+uvbytes>SHOT_LIVE_CAPACITY) return 0;
    if (info->uv<=info->y || info->uv-info->y<ybytes ||
        !view_span(info->y,ybytes) || !view_span(info->uv,uvbytes)) return 0;
    follow_teleconverter(route,info);
    return 1;
}

/* A display descriptor contains DMA addresses. Check both the DMA span and
 * the CPU alias before using it, including at section boundaries. */
static u32 pixels(u32 raw,u32 pitch,u32 rows,u32 row_bytes)
{
    enum { PAGE_TABLE=0xb2b74000u, SECTION_MASK=0xfff00000u };
    if (pitch<row_bytes || pitch>4096 || !rows) return 0;
    u32 bytes=pitch*(rows-1)+row_bytes;
    if (raw<0xb0000000u || raw>0xe0000000u-bytes) return 0;
    u32 alias=CALL(0x103c5a7bu,u32,u32)(raw);
    if (!alias || alias>0xffffffffu-bytes || ((raw^alias)&~SECTION_MASK)) return 0;
    for (u32 offset=0;;) {
        u32 address=raw+offset, page=address>>20, cpu_page=(alias+offset)>>20;
        u32 dma=WORD(PAGE_TABLE+4*page),cpu=WORD(PAGE_TABLE+4*cpu_page);
        if ((dma&(SECTION_MASK|0x40003u))!=((address&SECTION_MASK)|2u) ||
            (cpu&(SECTION_MASK|0x40003u))!=(dma&(SECTION_MASK|0x40003u))) return 0;
        offset+=0x100000u-(address&0xfffffu);
        if (offset>=bytes) return alias;
    }
}

static int scale(struct shot_layer *layer,u32 reg)
{
    layer->x_num=layer->x_den=layer->y_num=layer->y_den=1;
    u32 enabled=WORD(reg);
    if (!enabled) return 1;
    u32 x=WORD(reg+4),y=WORD(reg+8);
    layer->x_num=x&31;layer->x_den=(x>>8)&31;
    layer->y_num=y&31;layer->y_den=(y>>8)&31;
    return enabled==1 && !(x>>24) && layer->x_num && layer->x_den && layer->y_num && layer->y_den;
}

static int geometry(struct shot_layer *layer,u32 size,u32 position)
{
    layer->width=size&0xffffu;
    layer->height=(size>>16)&0x3fffu;
    layer->left=(short)position;
    layer->top=(position>>16)&0x3fffu;
    return layer->width && layer->width<=SHOT_MAX_SOURCE_WIDTH && !(layer->width&1u) &&
        layer->height && layer->height<=1280;
}

static int background(struct shot_layer *layer,u32 bank)
{
    if (!(WORD(bank+0x110)&1u)) return 1;
    u32 format=WORD(bank+0x200)&31u;
    if ((format!=BG_NV16 && format!=BG_NV12) || !geometry(layer,WORD(bank+0x204),WORD(bank+0x600)) ||
        (format==BG_NV12 && (layer->height&1u)) || !scale(layer,bank+0x400)) return 0;
    u32 slot=(WORD(bank+0x260)>>16)&3u;
    layer->format=format;
    layer->color_pitch=WORD(bank+0x240);
    layer->second_pitch=WORD(bank+0x250);
    layer->color=pixels(WORD(bank+0x210+4*slot),layer->color_pitch,layer->height,layer->width);
    u32 rows=format==BG_NV12 ? layer->height/2 : layer->height;
    layer->alpha_or_chroma=pixels(WORD(bank+0x220+4*slot),layer->second_pitch,rows,layer->width);
    return layer->color && layer->alpha_or_chroma;
}

static int overlay(struct shot_layer *layer,u32 regs)
{
    if (!(WORD(regs+0x110)&1u)) return 1;
    u32 canvas=WORD(regs+0x204),slot=(WORD(regs+0x214)>>16)&3u;
    u32 color=WORD(regs+0x440+4*slot),alpha=WORD(regs+0x4c0+4*slot);
    /* The auxiliary overlay can be enabled before it has received a surface. */
    if (!canvas && !color && !alpha) return 1;
    u32 format=WORD(regs+0x200)&7u;
    /* 1047ed56 validates each surface rectangle against the larger layer. */
    u32 start=WORD(regs+0x580+4*slot);
    layer->first_x=start&0xffffu;
    layer->first_y=(start>>16)&0x3fffu;
    if ((format!=UI_A4 && format!=UI_A8) ||
        !geometry(layer,WORD(regs+0x400+4*slot),WORD(regs+0x208)) ||
        layer->first_x+layer->width>(canvas&0xffffu) ||
        layer->first_y+layer->height>((canvas>>16)&0x3fffu) ||
        !scale(layer,regs+0x810)) return 0;
    layer->format=format;
    layer->color_pitch=WORD(regs+0x500+4*slot);
    layer->second_pitch=WORD(regs+0x540+4*slot);
    layer->color=pixels(color,layer->color_pitch,layer->height,2*layer->width);
    u32 alpha_bytes=format==UI_A4 ? layer->width/2 : layer->width;
    layer->alpha_or_chroma=pixels(alpha,layer->second_pitch,layer->height,alpha_bytes);
    return layer->color && layer->alpha_or_chroma;
}

static int describe(u32 output,enum shot_screen screen,struct shot_viewport *display)
{
    *display=(struct shot_viewport){0};
    /* The native background and OSD submitters both use this display driver.
     * The IRQ route and panel timing registers do not identify its surfaces. */
    u32 driver=WORD(0xb180856cu);
    int evf=output==Z72_EVF_OUTPUT;
    if ((driver!=0xb1801250u && driver!=0xb180126cu) ||
        Z72_DISPLAY_BYTE(0xb180854cu)!=evf) return 0;
    u32 offset=WORD(driver+4);
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0u)) return 0;
    u32 bank=0x20140000u+offset;
    display->bank=bank;
    display->width=evf ? 1280 : 1024;
    display->height=evf ? 960 : 682;
    if (screen==SCREEN_PLAYBACK &&
        (!background(&display->background,bank) || !display->background.width)) return 0;
    if (!overlay(&display->overlays[0],bank+0x2000)) return 0;
    return screen==SCREEN_LIVE || display->overlays[0].width || display->background.width;
}

static __attribute__((target("hwdiv"))) u32 source_coordinate(u32 at,int origin,u32 first,
                                                           u32 extent,u32 num,u32 den)
{
    int offset=(int)at-origin;
    if (offset<0) return OUTSIDE;
    u32 source=(u32)offset*den/num-first;
    return source<extent ? source : OUTSIDE;
}

static u32 color_bytes(const struct shot_layer *layer)
{
    return layer->format>=UI_A4 ? 2*layer->width : layer->width;
}

static u32 second_bytes(const struct shot_layer *layer)
{
    return layer->format==UI_A4 ? layer->width/2 : layer->width;
}

static void copy_layer(unsigned char *dst,const struct shot_viewport *display,const struct shot_layer *layer)
{
    if (!layer->width) return;
    u32 colors=color_bytes(layer),second=second_bytes(layer),stride=colors+second;
    void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    for (u32 y=0;y<SHOT_HEIGHT;++y) {
        u32 row=source_coordinate(y*display->height/SHOT_HEIGHT,layer->top,layer->first_y,
                                  layer->height,layer->y_num,layer->y_den);
        if (row==OUTSIDE) continue;
        copy(dst+y*stride,(const void *)(layer->color+row*layer->color_pitch),colors);
        if (layer->format==BG_NV12) row/=2;
        copy(dst+y*stride+colors,(const void *)(layer->alpha_or_chroma+row*layer->second_pitch),second);
    }
}

/* 106b8b60 keeps the last LCD/EVF draw list in fixed RAM. 10767e46
 * emits an optional center mark, then 1076872c emits top/left/right/bottom.
 * These coordinates already include the custom area and movie crop. */
static u32 movie_area(u32 output,const struct shot_viewport *view,struct shot_focus_box *box)
{
    enum { DRAW=0xb1fa4f58u, COMMANDS=DRAW+0x50u };
    u32 visible=output==Z72_EVF_OUTPUT ? 0xb181a62cu : 0xb181a624u;
    u32 kind=Z72_DISPLAY_BYTE(DRAW),count=HALF(DRAW+0x18);
    if (!WORD(visible) || (kind!=1 && kind!=7) || (count!=4 && count!=5) ||
        WORD(DRAW+0x14)!=COMMANDS) return 0;

    u32 first=COMMANDS+16*(count-4);
    u32 x=HALF(first+4),y=HALF(first+6),w=HALF(first+8),h=HALF(first+16+10);
    u32 index=WORD(first+12);
    if (w<4 || h<4 || x+w>view->width || y+h>view->height || index>27) return 0;
    u32 pos=x|(y<<16),horizontal=w|(2u<<16),vertical=2u|(h<<16);
    if (WORD(first+4)!=pos || WORD(first+8)!=horizontal ||
        WORD(first+20)!=pos || WORD(first+24)!=vertical ||
        WORD(first+36)!=pos+w-2 || WORD(first+40)!=vertical ||
        WORD(first+52)!=pos+((h-2)<<16) || WORD(first+56)!=horizontal) return 0;
    for (u32 i=0;i<4;++i)
        if (WORD(first+16*i+12)!=index) return 0;
    if (!WORD(visible) || Z72_DISPLAY_BYTE(DRAW)!=kind || HALF(DRAW+0x18)!=count) return 0;

    const unsigned short *rgb=CALL(0x1046ea43u,const unsigned short *,u32,u32,u32)(index,0,0);
    if (!rgb) return 0;
    u32 color=(rgb[0]>>8)|(rgb[1]&0xff00u)|((u32)(rgb[2]>>8)<<16);
    *box=(struct shot_focus_box){pos,w|(h<<16),2u|(2u<<16),color};
    return 1;
}

static u32 snapshot_focus(u32 bank,struct shot_focus_box *boxes)
{
    /* C 1.70's 1046cfb6 writes a separate hardware rectangle layer and
     * 1046d0d2 commits its two enable masks. Sample it before copying the OSD. */
    enum { HIGH_SLOTS=(1u<<(SHOT_FOCUS_SLOTS-32))-1 };
    for (u32 attempt=0;attempt<2;++attempt) {
        u32 low=WORD(bank+0x1c00),high=WORD(bank+0x1c04)&HIGH_SLOTS;
        u32 count=0;
        for (u32 slot=0;slot<SHOT_FOCUS_SLOTS;++slot) {
            u32 mask=slot<32 ? low : high;
            if (!(mask&(1u<<(slot&31u)))) continue;
            u32 reg=bank+4*slot;
            struct shot_focus_box box={
                WORD(reg+0x1800),WORD(reg+0x1900),WORD(reg+0x1a00),WORD(reg+0x1b00)
            };
            if (box.position==WORD(reg+0x1800) && box.size==WORD(reg+0x1900) &&
                box.lines==WORD(reg+0x1a00) && box.color==WORD(reg+0x1b00))
                boxes[count++]=box;
        }
        if (low==WORD(bank+0x1c00) && high==(WORD(bank+0x1c04)&HIGH_SLOTS)) return count;
    }
    return 0;
}

int screenshots_snapshot(u32 output,enum shot_screen screen,struct shot_display *display,
                         const struct shot_buffers *buffers)
{
    struct shot_viewport *viewport=&display->viewport;
    if (!describe(output,screen,viewport)) return 0;
    display->focus_count=0;
    if (screen==SCREEN_LIVE) {
        u32 area=display->movie ? movie_area(output,viewport,display->focus) : 0;
        display->focus_count=area+snapshot_focus(viewport->bank,display->focus+area);
    } else if (screen==SCREEN_PLAYBACK) copy_layer(buffers->base.data,viewport,&viewport->background);
    copy_layer(buffers->overlays[0].data,viewport,&viewport->overlays[0]);
    struct shot_viewport after;
    if (!describe(output,screen,&after)) return 0;
    const unsigned char *a=(const unsigned char *)viewport,*b=(const unsigned char *)&after;
    for (u32 i=0;i<sizeof(after);++i) if (a[i]!=b[i]) return 0;
    /* Movie AF is captured from the draw list. Never map or copy its bitmap. */
    if (screen!=SCREEN_LIVE || display->movie) return 1;

    /* The AF arrow surface can be republished independently of the primary
     * OSD. Validate it across its own copy. Focus rectangles have their own
     * hardware layer, so a stale arrow surface need not discard the shot. */
    u32 regs=viewport->bank+0x3000;
    struct shot_layer aux={0},check={0};
    if (!overlay(&aux,regs) || !aux.width) return 1;
    copy_layer(buffers->overlays[1].data,viewport,&aux);
    if (!overlay(&check,regs)) return 1;
    a=(const unsigned char *)&aux;
    b=(const unsigned char *)&check;
    for (u32 i=0;i<sizeof(aux);++i) if (a[i]!=b[i]) return 1;
    viewport->overlays[1]=aux;
    return 1;
}

static unsigned clip(int value)
{
    return value<0 ? 0u : value>255 ? 255u : (unsigned)value;
}

static void blend(unsigned char *dst,int y,int u,int v,unsigned alpha)
{
    int luma=y>16 ? y-16 : 0;
    u-=128;v-=128;
    unsigned blue=clip((298*luma+516*u+128)>>8),green=clip((298*luma-100*u-208*v+128)>>8);
    unsigned red=clip((298*luma+409*v+128)>>8),rest=255-alpha;
    dst[0]=(red*alpha+dst[0]*rest+127)/255;
    dst[1]=(green*alpha+dst[1]*rest+127)/255;
    dst[2]=(blue*alpha+dst[2]*rest+127)/255;
    dst[3]=255;
}

static int compose_layer(unsigned char *dst,const unsigned char *planes,const struct shot_viewport *display,
                         const struct shot_layer *layer,int gui_only)
{
    unsigned short columns[SHOT_WIDTH];
    u32 colors=color_bytes(layer),second=second_bytes(layer);
    for (u32 x=0;x<SHOT_WIDTH;++x)
        columns[x]=source_coordinate(x*display->width/SHOT_WIDTH,layer->left,layer->first_x,
                                     layer->width,layer->x_num,layer->x_den);
    for (u32 y=0;y<SHOT_HEIGHT;++y) {
        if (!(y&31u) && !screenshots_can_write(gui_only)) return 0;
        if (source_coordinate(y*display->height/SHOT_HEIGHT,layer->top,layer->first_y,
                              layer->height,layer->y_num,layer->y_den)==OUTSIDE)
            continue;
        const unsigned char *color=planes+y*(colors+second),*extra=color+colors;
        unsigned char *row=dst+y*SHOT_WIDTH*4;
        for (u32 x=0;x<SHOT_WIDTH;++x) {
            u32 sx=columns[x];
            if (sx==OUTSIDE) continue;
            if (layer->format<UI_A4) {
                u32 pair=sx&~1u;
                blend(row+4*x,color[sx],extra[pair],extra[pair+1],255);
            } else {
                u32 alpha=layer->format==UI_A8 ? extra[sx] : ((extra[sx/2]>>((sx&1u)*4))&15u)*17;
                if (alpha) {
                    const unsigned char *pair=color+4*(sx/2);
                    blend(row+4*x,pair[sx&1u],pair[2],pair[3],alpha);
                }
            }
        }
    }
    return 1;
}

/* The live consumer supplies the owned NV12 planes and their crop. Use
 * that geometry for the preview and the display geometry for its OSD. */
static int compose_live(unsigned char *out,const unsigned char *planes,const struct shot_frame *frame,
                        const struct shot_display *display)
{
    /* The movie destination is a rectangle within the same canvas as the AF
     * hardware layer. LCD 16:9 ends at y=629, Open Gate fills all 682 rows.
     * The queued crop already excludes padding and the AF layer is final. */
    u32 width=display->movie ? display->viewport.width : frame->right;
    u32 height=display->movie ? display->viewport.height : frame->bottom;
    unsigned short columns[SHOT_WIDTH];
    const unsigned char *uv=planes+frame->pitch*frame->rows;
    for (u32 x=0;x<SHOT_WIDTH;++x)
        columns[x]=source_coordinate(x*width/SHOT_WIDTH,frame->x,0,
                                     frame->width,frame->right-frame->x,frame->width);
    for (u32 y=0;y<SHOT_HEIGHT;++y) {
        if (!(y&31u) && !screenshots_can_write(0)) return 0;
        u32 sy=source_coordinate(y*height/SHOT_HEIGHT,frame->top_edge,0,
                                 frame->height,frame->bottom-frame->top_edge,frame->height);
        if (sy==OUTSIDE) continue;
        sy+=frame->top;
        const unsigned char *luma=planes+sy*frame->pitch,*chroma=uv+(sy/2)*frame->pitch;
        for (u32 x=0;x<SHOT_WIDTH;++x) {
            if (columns[x]==OUTSIDE) continue;
            u32 sx=columns[x]+frame->left,pair=sx&~1u;
            blend(out+4*(y*SHOT_WIDTH+x),luma[sx],chroma[pair],chroma[pair+1],255);
        }
    }
    return 1;
}

static __attribute__((target("hwdiv"))) u32 focus_edge(u32 at,u32 extent,u32 output)
{
    return at>=extent ? output : (at*output+extent-1u)/extent;
}

static void compose_focus(unsigned char *out,const struct shot_viewport *viewport,
                          const struct shot_focus_box *box)
{
    u32 x=box->position&0xffffu,y=(box->position>>16)&0x3fffu;
    u32 width=box->size&0xffffu,height=(box->size>>16)&0x3fffu;
    u32 line_x=(box->lines>>16)&63u,line_y=box->lines&63u;
    if (!width || !height || !line_x || !line_y || x>=viewport->width || y>=viewport->height) return;
    if (line_x>width) line_x=width;
    if (line_y>height) line_y=height;

    u32 left=focus_edge(x,viewport->width,SHOT_WIDTH);
    u32 left_inner=focus_edge(x+line_x,viewport->width,SHOT_WIDTH);
    u32 right_inner=focus_edge(x+width-line_x,viewport->width,SHOT_WIDTH);
    u32 right=focus_edge(x+width,viewport->width,SHOT_WIDTH);
    u32 top=focus_edge(y,viewport->height,SHOT_HEIGHT);
    u32 top_inner=focus_edge(y+line_y,viewport->height,SHOT_HEIGHT);
    u32 bottom_inner=focus_edge(y+height-line_y,viewport->height,SHOT_HEIGHT);
    u32 bottom=focus_edge(y+height,viewport->height,SHOT_HEIGHT);
    /* The rectangle register stores R, G, B from low to high byte. */
    const unsigned char color[4]={box->color,box->color>>8,box->color>>16,255};
    for (u32 row=top;row<bottom;++row) {
        unsigned char *pixels=out+row*SHOT_WIDTH*4;
        u32 edge=row<top_inner || row>=bottom_inner ? right : left_inner;
        for (u32 column=left;column<edge;++column)
            __builtin_memcpy(pixels+column*4,color,4);
        u32 start=edge>right_inner ? edge : right_inner;
        for (u32 column=start;column<right;++column)
            __builtin_memcpy(pixels+column*4,color,4);
    }
}

int screenshots_compose(const struct shot_buffers *buffers,const struct shot_display *display,
                        const struct shot_frame *frame)
{
    unsigned char *out=buffers->bitmap.data+SHOT_HEADER;
    for (u32 i=0;i<SHOT_WIDTH*SHOT_HEIGHT*4;i+=4) {
        out[i]=out[i+1]=out[i+2]=0;
        out[i+3]=255;
    }
    if (frame && !compose_live(out,buffers->base.data,frame,display)) return 0;
    const struct shot_viewport *viewport=&display->viewport;
    if (viewport->background.width &&
        !compose_layer(out,buffers->base.data,viewport,&viewport->background,1)) return 0;
    for (u32 i=0;i<2;++i) {
        if (viewport->overlays[i].width &&
            !compose_layer(out,buffers->overlays[i].data,viewport,&viewport->overlays[i],!frame)) return 0;
    }
    for (u32 i=0;i<display->focus_count;++i) compose_focus(out,viewport,&display->focus[i]);
    return 1;
}
