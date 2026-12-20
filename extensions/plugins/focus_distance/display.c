/* SPDX-License-Identifier: MIT */
#include "display_state.h"
#include "features.h"
#include "graphics.h"
#include "lcd_orientation.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    SCALE_DESCRIPTOR=0xb1821134u, SCALE_CONTROLS=0xb1820d74u,
    SNAPSHOT=0xb202be70u, LIVE_POOL=0xb202ce20u, LCD_ROOT=0xb202ce28u, EVF_ROOT=0xb202cfb8u,
    SCALE_LAYERS=16, SPRITE_PAINT=0x10650bd1u, RECT_PAINT=0x106eefb3u,
    /* Four free slots before the shared status row at 1189. */
    OBJECT_ID=0x2f22, FIRST_SLOT=1185,
    NO_DISTANCE=0, INFINITY_DISTANCE=0x7fffffffu
};

/* The native live GUI releases the owned rectangle and bitmap objects. */
enum { METERS, INFINITY_ICON };
static struct {
    u32 object, shown;
} hud[2][2];
static u32 last_output,lcd_orientation,lcd_scale_visible;

static int distance_hud_ready(void)
{
    return WORD(0x1094aa24u+58*4)==SCALE_DESCRIPTOR &&
        WORD(0x10949b30u+58*4)==0x1052806du &&
        WORD(SCALE_DESCRIPTOR+0x2c)==SCALE_CONTROLS && BYTE(SCALE_DESCRIPTOR+0x28)==20;
}

static int valid_ram(u32 addr,u32 size)
{
    return !(addr&3u) && addr>=0xb1800000u && addr<=0xc0000000u-size;
}

static u32 stock_scale(void)
{
    /* Widget 58 also owns a separate power-zoom indicator in state 2. */
    return BYTE(SNAPSHOT+0x320)==1 ? SCALE_CONTROLS+0x30u*(BYTE(SNAPSHOT+0x40) ? 12u : 4u) : 0;
}

static int scale_visible(u32 bar,u32 root)
{
    if (!bar) return 0;
    for (u32 layer=0;layer<2;++layer) {
        u32 control=bar+0x30u*layer,object=WORD(control+0x24);
        if (BYTE(control+1) && valid_ram(object,0xa0) &&
            WORD(object+0x48)==root && WORD(object+0x28)) return 1;
    }
    return 0;
}

static u32 scale_box(u32 bar,int evf,int infinity,u32 *bottom_right)
{
    u32 layout=CALL(0x10620b9du,u32,void)();
    if (layout>3) return 0;
    u32 left_top=WORD(bar+4+8*layout),right_bottom=WORD(bar+8+8*layout);
    u32 left=left_top&0xffff,right=right_bottom&0xffff,top=left_top>>16;
    u32 height=evf ? 44u : 27u,gap=evf ? 8u : 5u;
    if (left>=right || right>1280u || top<=height+gap || top>960u) return 0;
    u32 width=evf ? 192u : 128u;
    if (infinity) {
        /* Use the native infinity bitmap at its own size, centered over the bar. */
        u32 endpoint=bar-4*0x30u;
        u32 start=WORD(endpoint+4+8*layout),end=WORD(endpoint+8+8*layout);
        width=(end&0xffff)-(start&0xffff);
        height=(end>>16)-(start>>16);
        if (!width || width>64 || !height || height>64 || top<=height+gap) return 0;
    }
    if (width>right-left) return 0;
    left=(left+right-width)/2;
    right=left+width;
    *bottom_right=right|((top-gap)<<16);
    return left|((top-gap-height)<<16);
}

static u32 live_distance(void)
{
    if (CALL(0x10634177u,u32,u32)(0x2014)!=1) return NO_DISTANCE; /* Electronic Z path. */
    const u32 property=0x307du;
    u32 raw=0;
    if (!CALL(0x103466b7u,u32,u32,const u32 *,u32 *)(1,&property,&raw) || !raw) return NO_DISTANCE;
    u32 distance=CALL(0x103a78a5u,u32,u32)(raw);
    return distance==INFINITY_DISTANCE ? distance : (100u*distance+128u)/256u;
}

static void draw_rect(u32 *rect,u32 x,u32 y,u32 width,u32 height,u32 color)
{
    rect[4]=x|(y<<16);
    rect[5]=(x+width)|((y+height)<<16);
    rect[14]=color;
    CALL(0x106eefb3u,void,u32 *)(rect);
}

static struct z72_lcd_overlay_layout overlay_layout(u32 orientation)
{
    int quarter_turn=orientation==Z72_LCD_LEFT || orientation==Z72_LCD_RIGHT;
    return (struct z72_lcd_overlay_layout){orientation,quarter_turn ? -120 : 0,quarter_turn ? 40 : 0};
}

static u32 paint_stock(u32 painter,u32 object,u32 b,u32 c,u32 d)
{
    if (WORD(object+0x48)!=LCD_ROOT || z72_active_live_output()!=Z72_LCD_OUTPUT)
        return CALL(painter,u32,u32,u32,u32,u32)(object,b,c,d);
    const struct z72_lcd_overlay_layout layout=overlay_layout(z72_lcd_live_orientation());
    const struct z72_lcd_overlay_layout *previous=z72_graphics_overlay_exchange(&layout);
    u32 result=CALL(painter,u32,u32,u32,u32,u32)(object,b,c,d);
    z72_graphics_overlay_exchange(previous);
    return result;
}

static u32 paint_scale_bitmap(u32 a,u32 b,u32 c,u32 d)
{
    return paint_stock(SPRITE_PAINT,a,b,c,d);
}

static u32 paint_scale_rect(u32 a,u32 b,u32 c,u32 d)
{
    return paint_stock(RECT_PAINT,a,b,c,d);
}

static int bind_scale(void)
{
    int rebound=0;
    for (u32 layer=0;layer<SCALE_LAYERS;++layer) {
        u32 object=WORD(SCALE_CONTROLS+0x30u*layer+0x24);
        if (!valid_ram(object,0xa0) || WORD(object+0x48)!=LCD_ROOT) continue;
        u32 painter=WORD(object+0x4c);
        if (painter==SPRITE_PAINT || painter==RECT_PAINT) {
            WORD(object+0x4c)=painter==SPRITE_PAINT ? (u32)paint_scale_bitmap : (u32)paint_scale_rect;
            rebound=1;
        }
    }
    return rebound;
}

static void clear_lcd_scale(u32 orientation)
{
    const struct z72_lcd_overlay_layout layout=overlay_layout(orientation);
    const struct z72_lcd_overlay_layout *previous=z72_graphics_overlay_exchange(&layout);
    u32 rect[24]={0};
    rect[1]=rect[3]=6;
    rect[12]=LCD_ROOT;
    rect[13]=2;
    rect[17]=1;
    /* Include the lower alternate LCD scale row as well as the readout. */
    draw_rect(rect,231,366,259,71,0);
    z72_graphics_overlay_exchange(previous);
}

static void redraw_scale(void)
{
    for (u32 layer=0;layer<SCALE_LAYERS;++layer) {
        u32 object=WORD(SCALE_CONTROLS+0x30u*layer+0x24);
        if (valid_ram(object,0xa0) && WORD(object+0x48)==LCD_ROOT && WORD(object+0x28))
            WORD(object+0x44)=1;
    }
    WORD(LCD_ROOT+0x44)=1;
}

static void draw_digit(u32 *rect,u32 x,u32 y,u32 unit,u32 digit)
{
    static const unsigned char masks[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    static const unsigned char strokes[7][4]={
        {1,0,3,1},{4,1,1,3},{4,5,1,3},{1,8,3,1},
        {0,5,1,3},{0,1,1,3},{1,4,3,1}
    };
    for (u32 i=0;i<7;++i) {
        if (masks[digit]&(1u<<i)) {
            const unsigned char *s=strokes[i];
            draw_rect(rect,x+s[0]*unit,y+s[1]*unit,s[2]*unit,s[3]*unit,0xffffffffu);
        }
    }
}

/* A rectangle callback on the same native HUD list as the infinity sprite.
 * It owns the complete box so hiding or shrinking a number clears old pixels. */
static void paint_number(u32 object)
{
    if (!WORD(object+0x44)) return;
    u32 rect[24];
    for (u32 i=0;i<24;++i) rect[i]=WORD(object+4*i);
    u32 x=rect[4]&0xffff,y=rect[4]>>16;
    u32 width=(rect[5]&0xffff)-x,height=(rect[5]>>16)-y;
    u32 visible=rect[10];
    rect[10]=1;
    draw_rect(rect,x,y,width,height,0);
    if (!visible) return;

    u32 centimeters=WORD(object+8),meters=centimeters/100;
    unsigned char digits[8];
    u32 count=0;
    do {
        digits[count++]=meters%10;
        meters/=10;
    } while (meters);
    u32 unit=width==192u ? 3u : 2u;
    u32 ink_width=(6u*(count+2u)+12u)*unit;
    if (ink_width+2*unit>width || 11*unit>height) return;
    x+=(width-ink_width)/2;
    y+=(height-9u*unit)/2;
    draw_rect(rect,x-unit,y-unit,ink_width+2*unit,11*unit,0x000000b0u);
    while (count) {
        draw_digit(rect,x,y,unit,digits[--count]);
        x+=6*unit;
    }
    draw_rect(rect,x,y+8*unit,unit,unit,0xffffffffu);
    x+=3*unit;
    draw_digit(rect,x,y,unit,centimeters/10%10);
    draw_digit(rect,x+6*unit,y,unit,centimeters%10);
    x+=14*unit;
    /* Lower-case m, with the same baseline as the digits. */
    draw_rect(rect,x,y+3*unit,7*unit,unit,0xffffffffu);
    for (u32 i=0;i<3;++i)
        draw_rect(rect,x+3*i*unit,y+4*unit,unit,5*unit,0xffffffffu);
}

static void paint_distance(u32 object)
{
    if (WORD(object+0x48)!=LCD_ROOT || z72_active_live_output()!=Z72_LCD_OUTPUT) {
        paint_number(object);
        return;
    }
    const struct z72_lcd_overlay_layout layout=overlay_layout(z72_lcd_live_orientation());
    const struct z72_lcd_overlay_layout *previous=z72_graphics_overlay_exchange(&layout);
    paint_number(object);
    z72_graphics_overlay_exchange(previous);
}

static u32 owned_object(u32 slots,u32 root,int evf,int kind)
{
    u32 slot=FIRST_SLOT+evf*2+kind;
    u32 object=WORD(slots+4*slot);
    return object && object==hud[evf][kind].object && valid_ram(object,0x140) &&
        WORD(object)==OBJECT_ID && WORD(object+0x48)==root ? object : 0;
}

static void present(u32 object,u32 output)
{
    if (WORD(object+0x44) && !z72_display_work_pending() &&
        CALL(0x1052273fu,u32,void)() && !z72_display_work_pending() &&
        z72_active_live_output()==output)
        CALL(0x105218bbu,void,void)();
}

static void distance_hud_update(u32 output_before,int shooting_live)
{
    u32 output=z72_active_live_output();
    if (!output || output!=output_before || (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=output) {
        last_output=0;
        return;
    }
    int evf=output==Z72_EVF_OUTPUT;
    u32 root=evf ? EVF_ROOT : LCD_ROOT;
    u32 pool=WORD(LIVE_POOL);
    if (!valid_ram(pool,12) || HALF(pool+4)<FIRST_SLOT+4) return;
    u32 slots=WORD(pool+8);
    if (!valid_ram(slots,4*(FIRST_SLOT+4))) return;
    u32 bottom_right=0;
    u32 bar=shooting_live ? stock_scale() : 0;
    u32 top_left=scale_visible(bar,root) ? scale_box(bar,evf,0,&bottom_right) : 0;
    u32 value=top_left ? live_distance() : NO_DISTANCE;
    int kind=value==INFINITY_DISTANCE ? INFINITY_ICON : METERS;
    if (kind==INFINITY_ICON) {
        top_left=scale_box(bar,evf,1,&bottom_right);
        if (!top_left) value=NO_DISTANCE;
    }
    u32 slot=FIRST_SLOT+evf*2+kind;
    u32 object=owned_object(slots,root,evf,kind);
    u32 other=owned_object(slots,root,evf,kind^1);
    if (!value && !object && !other) return;
    if (z72_display_work_pending() || !CALL(0x1052336bu,u32,void)()) return;

    /* Clear the old number or bitmap in its own pass before showing the other. */
    if (other && (WORD(other+0x28) || WORD(other+0x44))) {
        CALL(0x106361b7u,void,u32,u32)(other,0);
        present(other,output);
        return;
    }
    if (!object && value) {
        if (WORD(slots+4*slot)) return;
        object=CALL(0x10634623u,u32,u32,u32,u32)(pool,0,slot);
        if (!object) return;
        hud[evf][kind].object=object;
        hud[evf][kind].shown=NO_DISTANCE;
        WORD(object)=OBJECT_ID;
        HALF(object+4)=kind==METERS ? 6 : 2;
        WORD(object+8)=kind==METERS ? value : (evf ? 0x1239u : 0x1238u);
        WORD(object+0xc)=kind==METERS ? 6 : 0;
        WORD(object+0x98)=WORD(object+0x10)=top_left;
        WORD(object+0x9c)=WORD(object+0x14)=bottom_right;
        WORD(object+0x18)=0; /* Centered. */
        WORD(object+0x28)=0;
        WORD(object+0x2c)=1;
        WORD(object+0x34)=kind==METERS ? 2 : 0x1000;
        WORD(object+0x38)=kind==METERS ? 0 : (evf ? 0x2f8 : 1);
        WORD(object+0x3c)=2;
        WORD(object+0x40)=0;
        WORD(object+0x48)=root;
        if (kind==METERS) {
            CALL(0x106ef00bu,void,u32,u32)(object,root);
            CALL(0x10739a7du,void,u32,u32)(object,(u32)paint_distance);
        } else {
            CALL(0x1065101bu,void,u32)(object);
            CALL(0x10739a7du,void,u32,u32)(object,(u32)paint_scale_bitmap);
        }
        CALL(0x10635cebu,void,u32,u32)(root,object);
    }
    if (!object) return;

    if (value && (WORD(object+0x98)!=top_left || WORD(object+0x9c)!=bottom_right)) {
        if (WORD(object+0x28) || WORD(object+0x44)) {
            /* Give the native painter one pass to clear the previous layout. */
            CALL(0x106361b7u,void,u32,u32)(object,0);
            value=NO_DISTANCE;
        } else {
            WORD(object+0x98)=WORD(object+0x10)=top_left;
            WORD(object+0x9c)=WORD(object+0x14)=bottom_right;
        }
    }
    if (value && (hud[evf][kind].shown!=value || last_output!=output || !WORD(object+0x28))) {
        if (kind==METERS) WORD(object+8)=value;
        CALL(0x1063618bu,void,u32,u32)(object,1);
        CALL(0x1063618bu,void,u32,u32)(root,1);
    }
    CALL(0x106361b7u,void,u32,u32)(object,value!=NO_DISTANCE);
    hud[evf][kind].shown=value;
    last_output=output;
    present(object,output);
}


static u32 gui_depth,output_before;

static int shooting_live(void)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),operation=BYTE(SNAPSHOT);
    return WORD(0xb25519b8u)<=1 && !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3) &&
        !BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu && !WORD(0xb181dabcu) &&
        !BYTE(SNAPSHOT+0x1a6) && (operation==0 || operation==2 || operation==5);
}

static void before_live(void)
{
    if (++gui_depth!=1) return;
    output_before=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    if (output_before!=Z72_LCD_OUTPUT || !shooting_live() || z72_photo_powering_off()) {
        lcd_scale_visible=0;
        return;
    }
    u32 orientation=z72_lcd_live_orientation();
    if (orientation!=lcd_orientation) {
        if (lcd_scale_visible && !z72_display_work_pending()) {
            clear_lcd_scale(lcd_orientation);
            redraw_scale();
        }
        lcd_orientation=orientation;
        last_output=0;
    }
    bind_scale();
}

static void after_live(void)
{
    if (gui_depth==1 && !z72_photo_powering_off()) {
        int live=shooting_live();
        if (output_before==Z72_LCD_OUTPUT && z72_active_live_output()==Z72_LCD_OUTPUT && live) {
            lcd_scale_visible=scale_visible(stock_scale(),LCD_ROOT);
            if (bind_scale() && lcd_orientation && lcd_scale_visible && !z72_display_work_pending()) {
                clear_lcd_scale(Z72_LCD_LANDSCAPE);
                redraw_scale();
                present(LCD_ROOT,Z72_LCD_OUTPUT);
            }
        }
        distance_hud_update(output_before,live);
    }
    --gui_depth;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_focus_distance={
    .prepare_hooks=distance_hud_ready,
    .update_live=before_live,.after_live=after_live,
    .before_live_idle=before_live,.after_live_idle=after_live
};
