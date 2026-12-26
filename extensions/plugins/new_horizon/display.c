/* SPDX-License-Identifier: MIT */
#include "horizon.h"
#include "display_state.h"
#include "graphics.h"
#include "inline_call.h"
#include "lcd_orientation.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define BYTE Z72_DISPLAY_BYTE
#define WORD Z72_DISPLAY_WORD

enum {
    NATIVE_HORIZON=0xb1821664u, LIVE_SNAPSHOT=0xb202be70u,
    LCD_SCENE=1, EVF_SCENE=3, UNMEASURABLE=6,
    NATIVE_OSD=0xb181d384u, RAIL_HALF_THICKNESS=6,
    /* Two 284 × 24 edge scales at 1280 × 960 set the upper bound. */
    MAX_PIXELS=2*284*24
};
enum { RAIL, GUIDE, MARK, LEVEL, INK_COUNT };

static const struct z72_inline_site paint_site={
    .site=0x106f0170u,.original=0x43f8e92du,.continuation=0x4d704870u,.island=0x100fff70u
};
static const struct z72_inline_site clear_site={
    .site=0x106ef50eu,.original=0xffc3f7ffu,.continuation=0xd1002c02u,.island=0x100fff68u
};

struct horizon_pixel {
    u32 location,underlay;
};

/* The GUI task saves only the pixels covered by the indicators. The long
 * line can cross other widgets, so clearing a bounding rectangle would
 * erase much more than the horizon. */
struct horizon_surface {
    volatile u32 *pixels;
    u32 used,orientation;
    unsigned short width,height;
    struct horizon_pixel backup[MAX_PIXELS];
};
static struct horizon_surface surfaces[2];
static u32 style;
static int clear_installed,paint_installed;

u32 horizon_style(void) { return __atomic_load_n(&style,__ATOMIC_ACQUIRE); }
void horizon_set_style(u32 value) { __atomic_store_n(&style,value,__ATOMIC_RELEASE); }

__attribute__((naked,noinline,aligned(4))) static u32 native_paint(void)
{
    __asm__ volatile("push.w {r3-r9,lr}\n ldr.w pc,[pc,#0]\n .word 0x106f0175");
}

static struct horizon_surface *surface(void)
{
    u32 scene=BYTE(NATIVE_HORIZON);
    if (scene==LCD_SCENE && BYTE(0xb181da91u)==0) return &surfaces[0];
    if (scene==EVF_SCENE && BYTE(0xb181da91u)==2) return &surfaces[1];
    return 0;
}

static const unsigned short *surface_size(void)
{
    return CALL(0x10635147u,const unsigned short *,u32)(0);
}

static volatile u32 *osd_pixels(void)
{
    /* Same allocation and uncached alias as the native horizon rectangle fill. */
    u32 address=WORD(NATIVE_OSD);
    if (!address) return 0;
    return CALL(0x103c5a7bu,volatile u32 *,u32)(address);
}

static u32 pixel_color(u32 ink)
{
    static const unsigned short palette[]={0x2e1,0x2da,0x2d7,0x7d};
    return __builtin_bswap32(((const u32 *)0x1092f3f0u)[palette[ink]]);
}

static void put_pixel(struct horizon_surface *target,int x,int y,u32 ink,u32 color)
{
    struct z72_lcd_box point=z72_lcd_rotate_box((struct z72_lcd_box){x,y,1,1},target->orientation);
    if ((u32)point.x>=target->width || (u32)point.y>=target->height || target->used==MAX_PIXELS)
        return;
    u32 index=point.y*target->width+point.x;
    u32 underlay=target->pixels[index];
    if (underlay==color) return;
    target->backup[target->used++]=(struct horizon_pixel){index*INK_COUNT+ink,underlay};
    target->pixels[index]=color;
}

static void restore_pixels(struct horizon_surface *previous)
{
    if (!previous || !previous->used) return;
    const unsigned short *size=surface_size();
    if (size[0]==previous->width && size[1]==previous->height && osd_pixels()==previous->pixels) {
        while (previous->used) {
            const struct horizon_pixel *pixel=&previous->backup[--previous->used];
            u32 index=pixel->location/INK_COUNT;
            if (previous->pixels[index]==pixel_color(pixel->location%INK_COUNT))
                previous->pixels[index]=pixel->underlay;
        }
    }
    previous->used=0;
}

/* Restore our indicators before the stock paint or hide path clears its footprint. */
static void clear_footprint(const short *rect,u32 width)
{
    restore_pixels(surface());
    if (BYTE(NATIVE_HORIZON)!=LCD_SCENE || !z72_graphics_clear_lcd_backdrop(rect))
        CALL(0x106ef499u,void,const short *,u32)(rect,width);
}

static int inclination(int angle)
{
    /* The native sample is in whole degrees. Fold each pitch axis about
     * 180 degrees, so the inverted pose also has a zero reference. */
    if (angle>270) return angle-360;
    if (angle>90) return angle-180;
    return angle;
}

static int scale_offset(int angle,int span)
{
    if (angle>30) angle=30;
    if (angle< -30) angle=-30;
    return angle*span/30;
}

static void draw_scale(struct horizon_surface *target,int x,int y,int angle,
                       int half_length,int unit,int vertical)
{
    const u32 colors[]={pixel_color(RAIL),pixel_color(GUIDE),pixel_color(MARK),pixel_color(LEVEL)};
    int offset=scale_offset(angle,half_length-5*unit);
    int start=offset<0 ? offset : 0;
    int end=offset>0 ? offset : 0;
    int thickness=RAIL_HALF_THICKNESS*unit;
    for (int along=-half_length;along<half_length;++along) {
        int center=along>=-unit && along<unit;
        int needle=along>=offset-unit && along<offset+unit;
        for (int across=-thickness;across<thickness;++across) {
            u32 ink=RAIL;
            if (across>=-unit && across<unit && along>=-half_length+3*unit &&
                along<half_length-3*unit)
                ink=!angle ? LEVEL : along>=start && along<=end ? MARK : GUIDE;
            if (center) ink=angle ? GUIDE : LEVEL;
            if (needle) ink=angle ? MARK : LEVEL;
            if (vertical) put_pixel(target,x+across,y-along,ink,colors[ink]);
            else put_pixel(target,x+along,y+across,ink,colors[ink]);
        }
    }
}

__attribute__((target("hwdiv")))
static void draw_type_a(struct horizon_surface *target,int width,int height,int roll,int pitch,int unit)
{
    /* The native horizon's 360-entry sin/cos tables use Q8 coefficients. */
    u32 index=(u32)(roll<0 ? roll+360 : roll);
    int cosine=((const short *)0x1094b1e0u)[index];
    int sine=((const short *)0x1094b4b0u)[index];
    int slope=sine*1024/cosine;
    int steepness=slope<0 ? -slope : slope;
    int extent=width/2-width/64;
    if (steepness) {
        int end_at_edge=(height/2-height/12)*1024/steepness;
        if (extent>end_at_edge) extent=end_at_edge;
    }
    int x=width/2,y=height/2;
    int center_gap=width/56,outer_gap=width/12,inner_end=outer_gap*2/3;
    u32 guide_color=pixel_color(GUIDE);
    int tick_half=height/22;
    int reference_half=width/44;
    for (int side=-1;side<=1;side+=2) {
        int center=y+side*height/6;
        for (int dy=-tick_half;dy<tick_half;++dy)
            for (int dx=-unit;dx<unit;++dx) put_pixel(target,x+dx,center+dy,GUIDE,guide_color);
        if (roll) {
            center=x+side*(outer_gap+reference_half);
            for (int dx=-reference_half;dx<reference_half;++dx)
                for (int dy=-unit;dy<unit;++dy) put_pixel(target,center+dx,y+dy,GUIDE,guide_color);
        }
    }

    /* The inner pitch marks follow the roll slope. On the Z50II, they
     * move up when the camera tilts forward and down when it tilts back. */
    int pitch_offset=scale_offset(pitch,height/8);
    u32 roll_ink=roll ? MARK : LEVEL,pitch_ink=pitch ? MARK : LEVEL;
    u32 roll_color=pixel_color(roll_ink),pitch_color=pixel_color(pitch_ink);
    for (int dx=-extent;dx<extent;++dx) {
        int distance=dx<0 ? -dx : dx;
        if (distance<center_gap || (distance>inner_end && distance<outer_gap)) continue;
        int inner=distance<=inner_end;
        int line_y=y+((dx*slope+512)>>10)+(inner ? pitch_offset : 0);
        u32 ink=inner ? pitch_ink : roll_ink,color=inner ? pitch_color : roll_color;
        for (int dy=-unit;dy<unit;++dy) put_pixel(target,x+dx,line_y+dy,ink,color);
    }
}

static u32 paint(void)
{
    u32 selected=horizon_style();
    if (selected==HORIZON_TYPE_C || BYTE(LIVE_SNAPSHOT+0x19e)!=3 || BYTE(LIVE_SNAPSHOT+0x1a6))
        return native_paint();
    struct horizon_surface *current=surface();
    if (!current || !WORD(NATIVE_OSD)) return native_paint();
    const unsigned short *size=surface_size();
    unsigned short width=size[0],height=size[1];
    if (!((width==720 && height==480) || (width==1024 && height==768) ||
          (width==1280 && height==960))) return native_paint();

    const volatile unsigned short *angles=(const volatile unsigned short *)(NATIVE_HORIZON+0x20);
    u32 roll=angles[0],pitch_a=angles[1],pitch_b=angles[2];
    CALL(0x106ef4dfu,void,void)();
    CALL(0x10635577u,void,void)();
    if (BYTE(NATIVE_HORIZON+0x26)!=UNMEASURABLE && roll<360 && pitch_a<360 && pitch_b<360) {
        current->pixels=osd_pixels();
        if (!current->pixels) return native_paint();
        int roll_angle=(int)((roll+45u)%90u)-45;
        int pitch=inclination(pitch_a),other=inclination(pitch_b);
        if (other*other>pitch*pitch) pitch=other;
        current->width=width;
        current->height=height;
        u32 orientation=current==&surfaces[0] && width==720 ? z72_lcd_live_orientation() : 0;
        current->orientation=orientation;
        int upright_width=width,upright_height=height;
        if (orientation==Z72_LCD_LEFT || orientation==Z72_LCD_RIGHT) {
            upright_width=height;
            upright_height=width;
        }
        int unit=width>=1024 ? 2 : 1;
        if (selected==HORIZON_TYPE_A) {
            draw_type_a(current,upright_width,upright_height,roll_angle,pitch,unit);
        } else {
            /* Leave room for the native LCD histogram, which ends at x=675. */
            int px=upright_width*19/20;
            draw_scale(current,upright_width/2,upright_height*5/6,roll_angle,upright_width/9,unit,0);
            draw_scale(current,px,upright_height/2,pitch,upright_width/9,unit,1);
        }
        CALL(0x10637aa9u,void,u32)(0);
    }
    CALL(0x1063618bu,void,u32,u32)(WORD(NATIVE_HORIZON+4),0);
    return 1;
}

int horizon_install(void)
{
    if (!clear_installed)
        clear_installed=z72_inline_call_install(&clear_site,(u32)clear_footprint)==Z72_INLINE_READY;
    if (clear_installed && !paint_installed)
        paint_installed=z72_inline_entry_install(&paint_site,(u32)paint)==Z72_INLINE_READY;
    return paint_installed;
}
