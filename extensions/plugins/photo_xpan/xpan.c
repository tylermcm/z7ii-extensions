/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "display_state.h"
#include "extension_settings.h"
#include "graphics.h"
#include "inline_call.h"
#include "photo_capture_state.h"
#include "photo_menu.h"
#include "xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(const volatile u16 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    CLEAR_RECT=0x42010017u, GRAPHICS_REGISTRY=0xb1808bf0u,
    GRAPHICS_TASK_ID=0xb1808bd0u,
    MAIN_OSD=0xb181d384u, LCD_SCRATCH=0xb181d388u, EVF_SCRATCH=0xb181d394u,
    VIEW_ORIGIN=0xb23cd1d0u, VIEW_END=0xb23cd1d4u,
    OSD_RAM_START=0xbd200000u, OSD_RAM_END=0xc3e00000u,
    MASTER_PAGE_TABLE=0xb2b74000u, UNCACHED_RAM_SECTION=0x14422u,
    SHADE=Z72_XPAN_SHADE,
    MASK_BANDS=4
};
struct rect { u32 x0,y0,x1,y1; };
struct viewport { u32 origin,end,extent; };
struct backdrop { u32 address,size; struct rect mask[MASK_BANDS]; };

static const struct z72_inline_site osd_clear_site={
    .site=0x10635c34u,.original=0xfb14f554u,.continuation=0xbd30b009u,.island=0x100ffd28u
};
/* Only the graphics task records canvases. The GUI's full clear owns its
 * buffer until its next submission and does not change these records. */
static struct backdrop backdrops[2][2];
static u32 selected,activation;
static u32 restore_area;
static int valid(u32 value) { return value<Z72_VIEW_COUNT; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("XPANVIEW",0x314e5058u,valid);
static u32 crop_enabled;
static int valid_crop(u32 value) { return value<=1u; }
static struct extension_settings_file crop_config=Z72_EXTENSION_SETTINGS("XPANCROP",0x31504358u,valid_crop);

static u32 teleconverter_request,teleconverter;

u32 z72_xpan_selection(void) { return __atomic_load_n(&selected,__ATOMIC_ACQUIRE); }
u32 z72_xpan_teleconverter(void) { return __atomic_load_n(&teleconverter,__ATOMIC_ACQUIRE); }

void z72_xpan_set_teleconverter(u32 area)
{
    if (area==Z72_VIEW_ORIGINAL || (area>=Z72_VIEW_COUNT && area<Z72_CROP_COUNT))
        __atomic_store_n(&teleconverter_request,area,__ATOMIC_RELEASE);
}

/* The crop changes only once earlier pictures are finished, so the frame
 * follows the crop in use now, not the one requested. The saved shape stays
 * visible until then, and whenever the teleconverter cannot crop. */
u32 z72_xpan_area(void)
{
    const u32 capture=z72_xpan_capture_area();
    return capture>=Z72_VIEW_COUNT && z72_xpan_live_source() ? capture : z72_xpan_selection();
}

int z72_xpan_photo_live(void)
{
    const u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),operation=BYTE(0xb202be70u);
    if (z72_photo_powering_off() || WORD(0xb25519b8u) ||
        BYTE(0xb1821b18u) || WORD(0xb202f728u)!=0xb1821b1cu ||
        HALF(0xb202c016u) || WORD(0xb181dabcu) ||
        (menu>=1 && menu<=3) || (playback>=1 && playback<=3) ||
        (operation!=0 && operation!=2 && operation!=5)) return 0;
    return 1;
}

/* The grid viewport uses edge coordinates. Native UI canvases can use a
 * smaller coordinate space than the panel, such as 720 x 480 on the LCD. */
static int viewport_axis(u32 first,u32 last,u32 extent)
{
    return first<last && last<=extent && first+last+8u>=extent && first+last<=extent+8u;
}

static u32 packed(u32 x,u32 y) { return x|(y<<16); }

static int valid_size(u32 size)
{
    return (u16)size>=480u && (u16)size<=1280u && (size>>16)>=320u && (size>>16)<=960u;
}

static int scanout_view(u32 output,struct viewport *view)
{
    const u32 driver=WORD(0xb180856cu);
    if (driver!=0xb1801250u && driver!=0xb180126cu) return 0;
    const u32 offset=WORD(driver+4);
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0u)) return 0;
    const u32 bank=0x20140000u+offset,route=output==Z72_LCD_OUTPUT ? 1u : 3u;
    if ((WORD(bank+0x1100)&255u)!=route || !(WORD(bank+0x110)&1u) ||
        !(WORD(bank+0x2110)&1u) || WORD(bank+0x400) || WORD(bank+0x2810) ||
        WORD(bank+0x2208) || (WORD(bank+0x2200)&31u)!=6u) return 0;
    const u32 format=WORD(bank+0x200)&31u;
    const u32 origin=WORD(bank+0x600),size=WORD(bank+0x204),extent=WORD(bank+0x2204);
    const u32 panel_w=WORD(bank+0x132c),panel_h=WORD(bank+0x1328);
    const u32 width=(u16)size,height=size>>16, left=(u16)origin,top=origin>>16;
    if ((format!=0 && format!=4) || width<480u || height<320u ||
        (u16)extent>panel_w || (extent>>16)>panel_h || panel_w>1280u || panel_h>960u ||
        left+width>(u16)extent || top+height>(extent>>16) ||
        driver!=WORD(0xb180856cu) || (WORD(bank+0x1100)&255u)!=route ||
        origin!=WORD(bank+0x600) || size!=WORD(bank+0x204) || extent!=WORD(bank+0x2204) ||
        /* The teleconverter turns the scaler off for moments. The whole picture is larger. */
        (z72_services->zoom_cropped && z72_services->zoom_cropped(size))) return 0;
    *view=(struct viewport){origin,packed(left+width,top+height),extent};
    return 1;
}

static __attribute__((target("hwdiv"))) int viewport(u32 output,u32 size,struct viewport *view)
{
    if (!valid_size(size)) return 0;
    const u32 w=(u16)size,h=size>>16;
    const u32 origin=WORD(VIEW_ORIGIN),end=WORD(VIEW_END);
    const int stable=origin==WORD(VIEW_ORIGIN) && end==WORD(VIEW_END);
    const u32 x0=(u16)origin,x1=(u16)end,y0=origin>>16,y1=end>>16;
    /* The producer's grid rectangle can lag panel routing. Prefer the
     * active preview's position and the OSD extent when both are unscaled. */
    if (scanout_view(output,view)) {
        const u32 x=(u16)view->origin,y=view->origin>>16;
        if (stable && viewport_axis(x0-x,x1-x,(u16)view->end-x) &&
            viewport_axis(y0-y,y1-y,(view->end>>16)-y)) {
            view->origin=origin;
            view->end=end;
        }
        return 1;
    }
    if (!stable) return 0;
    const u32 panel_w=output==Z72_LCD_OUTPUT ? 1024u : 1280u;
    const u32 panel_h=output==Z72_LCD_OUTPUT ? 682u : 960u;
    u32 x_scale=viewport_axis(x0,x1,w) ? w : panel_w;
    u32 y_scale=viewport_axis(y0,y1,h) ? h : panel_h;
    if (output==Z72_EVF_OUTPUT) {
        if (!viewport_axis(x0,x1,x_scale)) x_scale=1024u;
        if (!viewport_axis(y0,y1,y_scale)) y_scale=682u;
    }
    if (!viewport_axis(x0,x1,x_scale) || !viewport_axis(y0,y1,y_scale)) return 0;
    *view=(struct viewport){packed(x0*panel_w/x_scale,y0*panel_h/y_scale),
        packed((x1*panel_w+x_scale/2u)/x_scale,(y1*panel_h+y_scale/2u)/y_scale),
        packed(panel_w,panel_h)};
    return 1;
}

static __attribute__((target("hwdiv"))) void bands(const struct viewport *view,u32 size,u32 area,
                                                  struct rect mask[MASK_BANDS])
{
    static const unsigned char ratios[Z72_VIEW_COUNT][2]={
        [Z72_VIEW_XPAN]={65,24}, [Z72_VIEW_SQUARE]={1,1}, [Z72_VIEW_5_4]={5,4},
        [Z72_VIEW_4_3]={4,3}, [Z72_VIEW_16_9]={16,9}, [Z72_VIEW_2_1]={2,1},
        [Z72_VIEW_239_100]={239,100}
    };
    const u32 w=(u16)size,h=size>>16,x_scale=(u16)view->extent,y_scale=view->extent>>16;
    const u32 x0=(u16)view->origin,x1=(u16)view->end,y0=view->origin>>16,y1=view->end>>16;
    const u32 left=x0*w/x_scale,right=(x1*w+x_scale/2u)/x_scale;
    const u32 top=y0*h/y_scale,bottom=(y1*h+y_scale/2u)/y_scale;
    const u32 source=z72_xpan_live_source(),source_width=(u16)source,source_height=source>>16;
    struct z72_aspect_crop window;
    if (z72_aspect_crop(area,source_width,source_height,&window)) {
        const u32 sx=(window.left*(right-left)+source_width/2u)/source_width;
        const u32 sy=(window.top*(bottom-top)+source_height/2u)/source_height;
        mask[0]=(struct rect){left,top,right,top+sy};
        mask[1]=(struct rect){left,bottom-sy,right,bottom};
        mask[2]=(struct rect){left,top+sy,left+sx,bottom-sy};
        mask[3]=(struct rect){right-sx,top+sy,right,bottom-sy};
        return;
    }
    mask[2]=mask[3]=(struct rect){0};
    if (area>=Z72_VIEW_COUNT) {
        mask[0]=mask[1]=(struct rect){0};
        return;
    }
    const u32 across=(x1-x0)*ratios[area][1],down=(y1-y0)*ratios[area][0];
    /* Fit the ratio inside the native photo viewport before projecting to the
     * OSD. Its horizontal and vertical pixel scales can differ. */
    if (across<=down) {
        const u32 scale=ratios[area][0]*y_scale;
        const u32 inner=(across*h+scale/2u)/scale;
        const u32 shade=inner<bottom-top ? (bottom-top-inner)/2u : 0;
        mask[0]=(struct rect){left,top,right,top+shade};
        mask[1]=(struct rect){left,bottom-shade,right,bottom};
    } else {
        const u32 scale=ratios[area][1]*x_scale;
        const u32 inner=(down*w+scale/2u)/scale;
        const u32 shade=inner<right-left ? (right-left-inner)/2u : 0;
        mask[0]=(struct rect){left,top,left+shade,bottom};
        mask[1]=(struct rect){right-shade,top,right,bottom};
    }
}

/* An enlarged live view shows the crop itself and needs no shade. */
static u32 shaded_area(u32 area)
{
    return area>=Z72_VIEW_COUNT && z72_services->zoom_running && z72_services->zoom_running() ? Z72_VIEW_ORIGINAL : area;
}

static void frame(const struct viewport *view,u32 size,u32 area,struct rect mask[MASK_BANDS])
{
    if (shaded_area(area)!=Z72_VIEW_ORIGINAL) bands(view,size,area,mask);
    else for (u32 i=0;i<MASK_BANDS;++i) mask[i]=(struct rect){0};
}

static int ram(u32 address,u32 bytes)
{
    return !(address&3u) && address>=0xb0000000u && address<=0xc0000000u-bytes;
}

static int osd_buffer(u32 address)
{
    return address>=OSD_RAM_START && address<OSD_RAM_END &&
        (address==WORD(MAIN_OSD) || address==WORD(LCD_SCRATCH) || address==WORD(EVF_SCRATCH));
}

static u32 active_canvas(u32 *size)
{
    enum { GRAPHICS_SLOTS=33, SLOT_BYTES=24 };
    const u32 table=WORD(GRAPHICS_REGISTRY),bytes=GRAPHICS_SLOTS*SLOT_BYTES;
    if ((table&3u) || ((table<0x15e00000u || table>0x18b00000u-bytes) &&
        !ram(table,bytes))) return 0;
    const u32 target=BYTE(Z72_GRAPHICS_TARGET);
    const u32 index=CALL(0x1056a0dbu,u32,void)();
    if (!index || index>=GRAPHICS_SLOTS || table!=WORD(GRAPHICS_REGISTRY) ||
        target!=BYTE(Z72_GRAPHICS_TARGET)) return 0;
    const u32 entry=table+SLOT_BYTES*index,address=WORD(entry);
    if (BYTE(entry+8)!=target || WORD(entry+0x10) || !osd_buffer(address)) return 0;
    *size=HALF(entry+0xa)|((u32)HALF(entry+0xc)<<16);
    return address;
}

static u32 larger(u32 a,u32 b) { return a>b ? a : b; }
static u32 smaller(u32 a,u32 b) { return a<b ? a : b; }

static volatile u32 *osd_pixels(u32 address,u32 size)
{
    if (!valid_size(size) || (address&3u) || address<OSD_RAM_START) return 0;
    const u32 bytes=4u*(u16)size*(size>>16);
    if (address>OSD_RAM_END-bytes) return 0;
    /* The registered OSD address is the non-cacheable CPU view. The native
     * address converter can return a lower alias of the same physical RAM. */
    for (u32 section=address>>20;section<=(address+bytes-1u)>>20;++section)
        if (WORD(MASTER_PAGE_TABLE+4u*section)!=((section<<20)|UNCACHED_RAM_SECTION)) return 0;
    return (volatile u32 *)address;
}

static int same_rect(const struct rect *a,const struct rect *b)
{
    return a->x0==b->x0 && a->y0==b->y0 && a->x1==b->x1 && a->y1==b->y1;
}

static int visible_rect(const struct rect *r) { return r->x0<r->x1 && r->y0<r->y1; }

static int visible_mask(const struct rect mask[MASK_BANDS])
{
    for (u32 i=0;i<MASK_BANDS;++i)
        if (visible_rect(&mask[i])) return 1;
    return 0;
}

static int has_backdrop(const volatile u32 *pixels,u32 width,const struct rect *mask)
{
    if (!visible_rect(mask)) return 0;
    const u32 y=(mask->y0+mask->y1)/2u,w=mask->x1-mask->x0;
    for (u32 i=1;i<=3;++i)
        if (pixels[y*width+mask->x0+w*i/4u]==SHADE) return 1;
    return 0;
}

static int mask_drawn(const volatile u32 *pixels,u32 width,const struct rect mask[MASK_BANDS])
{
    for (u32 i=0;i<MASK_BANDS;++i)
        if (has_backdrop(pixels,width,&mask[i])) return 1;
    return 0;
}

struct osd_block { u32 p[8]; };
static const struct osd_block shade_block={{SHADE,SHADE,SHADE,SHADE,SHADE,SHADE,SHADE,SHADE}};
static const struct osd_block clear_block;

static inline u32 block_difference(const volatile u32 *pixels,u32 expected)
{
    u32 difference;
    /* Keep the uncached access in one load-multiple. A C copy can lower to
     * eight independent reads on this target. No floating-point state used. */
    __asm__ volatile(
        "ldmia %[pixels],{r2-r6,r8-r10}\n"
        "cmp %[expected],#0\n beq 1f\n"
        "eor r2,r2,%[expected]\n eor r3,r3,%[expected]\n"
        "eor r4,r4,%[expected]\n eor r5,r5,%[expected]\n"
        "eor r6,r6,%[expected]\n eor r8,r8,%[expected]\n"
        "eor r9,r9,%[expected]\n eor r10,r10,%[expected]\n"
        "1: orr r2,r2,r3\n orr r4,r4,r5\n orr r6,r6,r8\n orr r9,r9,r10\n"
        "orr r2,r2,r4\n orr r6,r6,r9\n orr %[difference],r2,r6\n"
        : [difference] "=r"(difference)
        : [pixels] "r"(pixels), [expected] "r"(expected)
        : "r2","r3","r4","r5","r6","r8","r9","r10","cc","memory");
    return difference;
}

static void shade_pixels(volatile u32 *pixels,u32 width,const struct rect *box,int erase)
{
    const struct osd_block *fill=erase ? &clear_block : &shade_block;
    const u32 expected=erase ? SHADE : 0, mask=erase ? ~0u : 0xff000000u;
    for (u32 y=box->y0;y<box->y1;++y) {
        volatile u32 *pixel=pixels+y*width+box->x0;
        const volatile u32 *end=pixels+y*width+box->x1;
        while (pixel<end) {
            /* The graphics task owns this uncached canvas after GPU completion.
             * Blank background dominates a full seed. Move aligned blocks
             * together, and leave mixed blocks to the original pixel rule. */
            if (!((u32)pixel&31u) && end-pixel>=8 && !(block_difference(pixel,expected)&mask)) {
                __asm__ volatile("ldmia %1,{r2-r6,r8-r10}\n stmia %0!,{r2-r6,r8-r10}"
                    : "+r"(pixel) : "r"(fill)
                    : "r2","r3","r4","r5","r6","r8","r9","r10","memory");
                continue;
            }
            const u32 value=*pixel;
            if (erase) {
                if (value==SHADE) *pixel=0;
            } else if (!(value>>24)) *pixel=SHADE;
            ++pixel;
        }
    }
}

static u32 draw(volatile u32 *message)
{
    if (message[4]!=CLEAR_RECT ||
        (message[3]!=Z72_GRAPHICS_COMPLETE && message[3]!=(u32)z72_graphics_defer_completion) ||
        !ram(message[5],7u*4u)) return 0;
    const u32 output=z72_settled_output();
    if (!output) return 0;
    const u32 area=z72_xpan_area();
    int paint=area!=Z72_VIEW_ORIGINAL && z72_xpan_photo_live();
    u32 size=0;
    struct rect mask[MASK_BANDS];
    const u32 address=active_canvas(&size);
    if (!address) return 0;
    const int scratch=address!=WORD(MAIN_OSD);
    struct backdrop *last=&backdrops[output==Z72_EVF_OUTPUT][scratch];
    struct backdrop *other=&backdrops[output!=Z72_EVF_OUTPUT][scratch];
    if (!paint && !last->address && !other->address) return 0;
    volatile u32 *pixels=osd_pixels(address,size);
    if (!pixels) return 0;
    if (other->address==address) {
        if (other->size==size) *last=*other;
        other->address=0;
    }
    if (last->address!=address || last->size!=size) last->address=0;
    if (paint) {
        struct viewport view;
        if (!viewport(output,size,&view)) return 0;
        frame(&view,size,area,mask);
        paint=visible_mask(mask);
    }
    if (!paint && !last->address) return 0;
    const volatile u32 *source=(const volatile u32 *)message[5];
    const u32 height=size>>16,width=(u16)size;
    const u32 x=source[0],y=source[1],w=source[2],h=source[3];
    if (source[4] || source[5] || source[6] || x>=width || y>=height ||
        !w || !h || w>width-x || h>height-y) return 0;
    const struct rect clear={x,height-y-h,x+w,height-y};
    int erase=last->address && !paint;
    if (last->address && paint)
        for (u32 i=0;i<MASK_BANDS;++i) erase|=!same_rect(&last->mask[i],&mask[i]);
    int seed=paint && (!last->address || erase);
    struct rect dirty[MASK_BANDS];
    int hit=0;
    if (paint) {
        for (u32 i=0;i<MASK_BANDS;++i) {
            const struct rect *band=&mask[i];
            dirty[i]=(struct rect){larger(band->x0,clear.x0),larger(band->y0,clear.y0),
                smaller(band->x1,clear.x1),smaller(band->y1,clear.y1)};
            hit|=visible_rect(&dirty[i]);
        }
        if (!seed)
            seed=!mask_drawn(pixels,width,mask);
        if (!hit && !seed && output!=Z72_LCD_OUTPUT) return 0;
    }

    /* The first clear can be just one widget rectangle. Seed the whole mask
     * on the active canvas, preserving any widgets that have already painted. */
    u32 local[7]={message[0],message[1],message[2],(u32)z72_graphics_defer_completion,
                  message[4],message[5],0};
    const int custom=z72_graphics_draw_content_after(draw,local);
    if (!hit && !seed && !erase && !custom) goto complete;
    if (z72_settled_output()!=output) goto complete;
    CALL(0x105a8b43u,void,void)();
    if (z72_settled_output()!=output) goto complete;
    /* The LCD reference can clear the entire canvas for a widget update. */
    if (custom && paint && !seed)
        seed=!mask_drawn(pixels,width,mask);
    if (erase) {
        for (u32 i=0;i<MASK_BANDS;++i)
            if (visible_rect(&last->mask[i])) shade_pixels(pixels,width,&last->mask[i],1);
        last->address=0;
    }
    if (paint) {
        for (u32 i=0;i<MASK_BANDS;++i) {
            const struct rect *box=seed ? &mask[i] : &dirty[i];
            if (visible_rect(box)) shade_pixels(pixels,width,box,0);
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
    if (seed) {
        last->address=address;
        last->size=size;
        for (u32 i=0;i<MASK_BANDS;++i) last->mask[i]=mask[i];
    }
complete:
    message[6]=local[6];
    CALL(message[3],void,u32,u32)(0x42010062u,local[6]);
    return 1;
}

static u32 clear_osd(const void *request,u32 timeout)
{
    const u32 result=CALL(0x1038a261u,u32,const void *,u32)(request,timeout);
    const u32 area=z72_xpan_area();
    if (result!=1u || area==Z72_VIEW_ORIGINAL) return result;
    const u32 output=z72_settled_output();
    if (!output || !z72_xpan_photo_live()) return result;
    const u16 *dma=request;
    const u32 address=((const u32 *)request)[2],width=dma[1]/4u,height=dma[3];
    if (!osd_buffer(address)) return result;
    struct rect mask[MASK_BANDS];
    struct viewport view;
    const u32 size=width|(height<<16);
    if (dma[0] || dma[1]!=dma[2] || (dma[1]&3u) || dma[6] || dma[7] ||
        !viewport(output,size,&view)) return result;
    frame(&view,size,area,mask);
    if (!visible_mask(mask)) return result;
    volatile u32 *pixels=osd_pixels(address,size);
    if (!pixels) return result;
    /* Whole-canvas DMA clears bypass the queued graphics clear. At this call
     * site the GUI still owns its freshly cleared canvas. */
    for (u32 i=0;i<MASK_BANDS;++i)
        for (u32 y=mask[i].y0;y<mask[i].y1;++y)
            for (u32 x=mask[i].x0;x<mask[i].x1;++x)
                pixels[y*width+x]=SHADE;
    __asm__ volatile("dsb sy" ::: "memory");
    return result;
}

static int prepare_display(void)
{
    if (activation==Z72_INLINE_BUSY)
        activation=z72_inline_call_install(&osd_clear_site,(u32)clear_osd);
    return activation==Z72_INLINE_READY;
}

static void load(void)
{
    const int area=extension_settings_select(&config);
    restore_area=area>0 ? (u32)area : Z72_VIEW_ORIGINAL;
    __atomic_store_n(&crop_enabled,extension_settings_select(&crop_config)==1,__ATOMIC_RELEASE);
}

static void update_teleconverter(void)
{
    const u32 request=__atomic_load_n(&teleconverter_request,__ATOMIC_ACQUIRE);
    if (request==z72_xpan_teleconverter()) return;
    /* Cropped pictures need a visible frame. Install its display hook first. */
    if (request && (!z72_settled_output() || !z72_xpan_photo_live() || !prepare_display())) return;
    __atomic_store_n(&teleconverter,request,__ATOMIC_RELEASE);
}

static void update(void)
{
    /* The shade of the last redraw. Later clears repeat it without another one. */
    static u32 drawn_area,drawn_source;
    update_teleconverter();
    z72_xpan_jpeg_update();
    const u32 output=z72_settled_output();
    if (!output || !z72_xpan_photo_live()) return;
    if (restore_area) {
        if (!prepare_display()) {
            if (activation!=Z72_INLINE_BUSY) restore_area=Z72_VIEW_ORIGINAL;
            return;
        }
        __atomic_store_n(&selected,restore_area,__ATOMIC_RELEASE);
        restore_area=Z72_VIEW_ORIGINAL;
        z72_photo_menu_refresh_status(&z72_xpan_menu);
    }
    /* A redraw makes every control blink. An enlarged live view has no shade,
     * so switching the teleconverter usually needs none. */
    const u32 area=shaded_area(z72_xpan_area()),source=area ? z72_xpan_live_source() : 0;
    if (area==drawn_area && source==drawn_source) return;
    /* Without its task, the stock clear takes the direct renderer path and
     * never dispatches the command through the extension's graphics hook. */
    if (!HALF(GRAPHICS_TASK_ID) || CALL(0x106316d5u,u32,void)()!=output ||
        z72_display_work_pending()) return;
    u32 size=0;
    if (!active_canvas(&size) || !valid_size(size)) return;
    struct viewport view;
    if (area!=Z72_VIEW_ORIGINAL && !viewport(output,size,&view)) return;
    /* A mode change gets one redraw. Output and geometry changes are handled
     * by the native clear messages. Let the native GUI present its own OSD. */
    if (z72_settled_output()!=output) return;
    drawn_area=area;
    drawn_source=source;
    const u32 whole[7]={0,0,(u16)size,size>>16,0,0,0};
    CALL(0x105a9669u,void,const u32 *)(whole);
    if (z72_settled_output()==output) CALL(0x10554cf9u,void,void)();
}

int z72_xpan_save(u32 value)
{
    if (!valid(value)) return 0;
    if (!restore_area && value==z72_xpan_selection()) return 1;
    if ((value && !prepare_display()) || !extension_settings_save(&config,value)) return 0;
    restore_area=Z72_VIEW_ORIGINAL;
    __atomic_store_n(&selected,value,__ATOMIC_RELEASE);
    return 1;
}

int z72_xpan_crop_enabled(void) { return __atomic_load_n(&crop_enabled,__ATOMIC_ACQUIRE); }

int z72_xpan_save_crop(u32 enabled)
{
    if (!valid_crop(enabled)) return 0;
    if (enabled==(u32)z72_xpan_crop_enabled()) return 1;
    if (!extension_settings_save(&crop_config,enabled)) return 0;
    __atomic_store_n(&crop_enabled,enabled,__ATOMIC_RELEASE);
    return 1;
}

/* Playback can come before the first live view, so do not wait for that. If the
 * installer is busy now, z72_xpan_jpeg_update() asks again. */
static void install_hooks(void) { z72_xpan_jpeg_playback_ready(); }

static void register_services(struct z72_services *services)
{
    services->stale_photo=z72_xpan_stale_metadata;
    services->photo_metadata=z72_xpan_log_metadata;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_photo_xpan={
    .setup=&z72_xpan_menu,.load_settings=load
};

/* The teleconverter also needs frame, JPEG, NEF and playback handling. */
const struct z72_feature z72_photo_crop={
    .register_services=register_services,
    .install_hooks=install_hooks,
    .after_live=update,.after_live_idle=update,
    .before_card_peer=z72_xpan_nef_xmp_peer,.photo_events=&z72_xpan_photo_events,
    .playback=&z72_xpan_playback_client,
    .draw_content=draw,.diagnostics=&z72_xpan_playback_diagnostics
};
