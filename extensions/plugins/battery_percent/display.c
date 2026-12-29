/* SPDX-License-Identifier: MIT */
#include "battery.h"
#include "display_state.h"
#include "live_draw.h"
#include "graphics.h"
#include "lcd_orientation.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum { DISPLAY_SNAPSHOT=0xb202be70u,DISPLAY_SCENE=0xb181da91u };
static u32 battery_painting,gui_depth,previous_output;

/* A spare regular-object slot in the native live GUI's own container. Its
 * normal teardown releases the text object and font cache with the other HUD
 * controls. Never replace a slot occupied by another native control. */
#define BATTERY_POOL_SLOT 1199u
#define BATTERY_LABEL_SLOT 286u
#define BATTERY_TEXT_ID 0x2f20u
static u32 battery_sampled,battery_sample_tick,battery_sample_source;
static u32 battery_percent=0xffffffffu;
static u32 battery_text_value=0xffffffffu,battery_text_object,battery_text_orientation;

int battery_ready(void)
{
    return WORD(0x10949b30u+18u*4)==0x1052498du && WORD(0x120687f0u)==Z72_FONT_RENDER;
}

static u32 battery_owned_object(void)
{
    /* Revalidate ownership after a native GUI container rebuild. */
    u32 container=WORD(0xb202ce20u);
    if (container<0xb1800000u || container>=0xc0000000u || (container&3u) ||
        *(volatile unsigned short *)(container+4)<=BATTERY_POOL_SLOT) return 0;
    u32 slots=WORD(container+8);
    if (slots<0xb1800000u || slots>=0xc0000000u-4*(BATTERY_POOL_SLOT+1) || (slots&3u)) return 0;
    u32 object=WORD(slots+4*BATTERY_POOL_SLOT);
    return object && object==battery_text_object && WORD(object)==BATTERY_TEXT_ID ? object : 0;
}

static void battery_dirty(void)
{
    /* Repaint last in the same LCD list when AF redraws the native layers. */
    if (!battery_enabled()) return;
    u32 object=battery_owned_object();
    if (object && WORD(object+0x28)) WORD(object+0x44)=1;
}

static u32 battery_native_text(u32 a,u32 b,u32 c,u32 d)
{
    u32 result=CALL(0x10650bd1u,u32,u32,u32,u32,u32)(a,b,c,d);
    battery_dirty();
    return result;
}

static u32 battery_native_rectangle(u32 a,u32 b,u32 c,u32 d)
{
    u32 result=CALL(0x106eefb3u,u32,u32,u32,u32,u32)(a,b,c,d);
    battery_dirty();
    return result;
}

static u32 native_bound;

static u32 battery_hook_native(int enable)
{
    u32 rebound=0;
    /* Only RAM object callbacks are replaced. Constructors can restore their
     * native painter during a GUI rebuild; bind those again after the pass
     * and refresh the percentage once to cover that already-painted frame. */
    for (u32 i=0;i<10;++i) for (u32 j=0;j<2;++j) {
        u32 object=WORD(0xb2bb22e8u+48*i+0x24+4*j);
        if (object<0xb1800000u || object>=0xc0000000u || (object&3u)) continue;
        u32 painter=WORD(object+0x4c);
        if (enable && (painter==0x10650bd1u || painter==0x106eefb3u)) {
            WORD(object+0x4c)=painter==0x10650bd1u ?
                (u32)battery_native_text : (u32)battery_native_rectangle;
            rebound=1;
        } else if (!enable && (painter==(u32)battery_native_text || painter==(u32)battery_native_rectangle)) {
            WORD(object+0x4c)=painter==(u32)battery_native_text ? 0x10650bd1u : 0x106eefb3u;
        }
    }
    native_bound=enable;
    return rebound;
}

static void retire(u32 object)
{
    if (!object || !WORD(object+0x28)) return;
    CALL(0x106361b7u,u32,u32,u32)(object,0);
    /* A final dirty text node would cover the restored native hatch. */
    WORD(object+0x44)=0;
    CALL(0x10554cf9u,void,void)();
}

static struct z72_lcd_box battery_box(u32 orientation)
{
    struct z72_lcd_box box={2,396,60,32};
    if (orientation==Z72_LCD_LEFT || orientation==Z72_LCD_RIGHT) {
        box.x+=Z72_LCD_PORTRAIT_BATTERY_DX;
        box.y+=Z72_LCD_PORTRAIT_BATTERY_DY;
    }
    return box;
}

static void clear_old_layout(u32 orientation)
{
    u32 object=battery_owned_object();
    if (orientation==battery_text_orientation || !object || !WORD(object+0x28) ||
        z72_display_work_pending()) return;
    struct z72_lcd_box box=z72_lcd_rotate_box(battery_box(battery_text_orientation),battery_text_orientation);
    /* Clear the old battery before the native pass draws nearby controls. */
    u32 args[7]={(u32)box.x,(u32)(Z72_LCD_HEIGHT-box.y-box.h),(u32)box.w,(u32)box.h,0,0,0};
    CALL(0x105a9669u,void,const u32 *)(args);
}

static void battery_prepare(void)
{
    if (!native_bound || battery_enabled()) return;
    /* The percentage belongs to the LCD scene. A photo EVF preset has
     * no battery option. Keep the LCD object until its own page is active
     * again so leaving the panel does not invalidate the EVF snapshot. */
    if (z72_live_photo_ready() &&
        (previous_output==Z72_EVF_OUTPUT || z72_output_switching())) return;
    if (z72_display_work_pending()) return;
    battery_hook_native(0);
    retire(battery_owned_object());
}

static u32 battery_read_percent(void)
{
    u32 info[20];
    const unsigned char *flags=(const unsigned char *)info;
    CALL(0x103f9a2bu,void,u32 *)(info);
    /* Battery info selects the dual-slot page at +0x05. That page uses
     * +0x07 to highlight the supplying slot and checks validity per slot. */
    if (flags[0x05]!=1) return info[0x18/4];
    if (flags[0x07]==1 && flags[0x22]==1) return info[0x30/4];
    if (flags[0x07]==2 && flags[0x3a]==1) return info[0x48/4];
    return 0xffffffffu;
}

static void rearm_battery(void)
{
    u32 object=battery_owned_object();
    if (object && WORD(object+0x28) && WORD(object+0x48)==0xb202ce28u) {
        WORD(object+0x44)=1;
        WORD(0xb202ce28u+0x44)=1;
    }
}

static u32 battery_painter(u32 object,u32 next,u32 c,u32 d)
{
    if (WORD(object+0x28)) {
        /* A retained LCD object can be dirty during both native draws.
         * Keep the five backdrop rectangles and the text in the final one. */
        if (object==battery_text_object && WORD(object+0x48)==0xb202ce28u &&
            z72_live_defer_lcd_paint(rearm_battery)) return 1;
        /* Redraw the whole silhouette: the stock glyph's visible frame is
         * inset from its layout box, so an interior-only cover clips it.
         * Keep a two-pixel white frame with transparent padding. Native RGBA
         * zero clears the old OSD pixels and skips the fill, removing the
         * stock hatch and old digits rather than blending over them. */
        static const unsigned short rectangles[5][4]={
            {2,396,62,428},{8,398,60,426},{10,400,58,424},
            {3,405,8,419},{5,407,8,417}
        };
        u32 backdrop[24];
        for (u32 i=0;i<24;++i) backdrop[i]=WORD(object+4*i);
        backdrop[1]=6;
        backdrop[2]=0;
        backdrop[3]=6;
        backdrop[13]=2; /* Direct RGBA color, rather than a palette index. */
        for (u32 i=0;i<5;++i) {
            backdrop[4]=rectangles[i][0]|((u32)rectangles[i][1]<<16);
            backdrop[5]=rectangles[i][2]|((u32)rectangles[i][3]<<16);
            backdrop[14]=(i==1 || i==3) ? 0xffffffffu : 0u;
            backdrop[17]=1;
            CALL(0x106eefb3u,void,u32 *,u32,u32,u32)(backdrop,next,c,d);
        }
    }
    __atomic_store_n(&battery_painting,1,__ATOMIC_RELEASE);
    u32 result=CALL(0x10650bd1u,u32,u32,u32,u32,u32)(object,next,c,d);
    __atomic_store_n(&battery_painting,0,__ATOMIC_RELEASE);
    return result;
}

__attribute__((noinline)) static int battery_update(u32 output_before)
{
    /* Preserve an unexpired sample while the LCD is parked. The first
     * LCD draw still checks source changes and the one-second deadline. */
    if (z72_live_photo_ready() &&
        (output_before==Z72_EVF_OUTPUT || z72_output_switching())) return 0;
    if (!battery_enabled()) {
        battery_sampled=0;
        return 0;
    }
    u32 container=WORD(0xb202ce20u);
    if (container<0xb1800000u || container>=0xc0000000u || (container&3u)) return 0;
    if (*(volatile unsigned short *)(container+4)<=BATTERY_POOL_SLOT) return 0;
    u32 slots=WORD(container+8);
    if (slots<0xb1800000u || slots>=0xc0000000u-4*(BATTERY_POOL_SLOT+1) || (slots&3u)) return 0;
    u32 object=WORD(slots+4*BATTERY_POOL_SLOT);
    if (object && (object<0xb1800000u || object>=0xc0000000u || (object&3u) ||
                   object!=battery_text_object || WORD(object)!=BATTERY_TEXT_ID)) return 0;
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    u32 mode=WORD(0xb25519b8u),state=BYTE(DISPLAY_SNAPSHOT+0x1a7),op=BYTE(DISPLAY_SNAPSHOT);
    /* Both photo (0) and movie (1) use the live LCD's native battery layers.
     * Native battery masks allow all four movie display states (0..3),
     * including the alternate layout used while recording. Requiring zero
     * here hid the percentage until the camera returned to standby. */
    u32 visible=output_before==1 && (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==1 &&
        !BYTE(DISPLAY_SCENE) && mode<=1 && !BYTE(0xb1821b18u) &&
        WORD(0xb202f728u)==0xb1821b1cu &&
        (op==0 || op==2 || op==5 || op==Z72_LIVE_AF_ADJUST ||
         (mode==0 && op==Z72_LIVE_METERING_ADJUST)) && !BYTE(DISPLAY_SNAPSHOT+0x1a6) &&
        (mode==1 ? state<=3 : !state) && !WORD(0xb181dabcu) &&
        !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
    u32 icon=0;
    for (u32 i=0;i<10;++i) icon|=BYTE(0xb2bb22e9u+48*i);
    visible=visible && icon;
    if (z72_display_work_pending() || !CALL(0x1052336bu,u32,void)()) return 0;
    if (!visible) {
        if (object) CALL(0x106361b7u,u32,u32,u32)(object,0);
        battery_sampled=0;
        return 0;
    }
    u32 now=CALL(0x1062e59du,u32,void)();
    /* The native live battery painter uses this field for its slot label. */
    u32 source=BYTE(DISPLAY_SNAPSHOT+0x1c3);
    if (!battery_sampled || source!=battery_sample_source || now-battery_sample_tick>=1000u) {
        battery_percent=battery_read_percent();
        battery_sample_tick=now;
        battery_sample_source=source;
        battery_sampled=1;
    }
    if (battery_percent>100) {
        retire(object);
        return 0;
    }
    if (!WORD(0xb20287b8u+12*BATTERY_LABEL_SLOT)) return 0;
    u32 rebound=battery_hook_native(1);
    u32 created=!object;
    if (created) {
        object=CALL(0x10634623u,u32,u32,u32,u32)(container,0,BATTERY_POOL_SLOT);
        if (!object) return 0;
        WORD(object)=BATTERY_TEXT_ID;
        *(volatile unsigned short *)(object+4)=2;
        WORD(object+8)=BATTERY_LABEL_SLOT;
        WORD(object+0xc)=2;
        WORD(object+0x10)=10u|(400u<<16);
        WORD(object+0x14)=60u|(424u<<16);
        WORD(object+0x18)=0; /* Native horizontal centering. */
        WORD(object+0x28)=0;
        WORD(object+0x2c)=1;
        WORD(object+0x34)=WORD(object+0x3c)=0x1000;
        WORD(object+0x38)=1;
        WORD(object+0x40)=0x2ed;
        WORD(object+0x48)=0xb202ce28u;
        WORD(object+0x98)=WORD(object+0x10);
        WORD(object+0x9c)=WORD(object+0x14);
        CALL(0x1065101bu,void,u32)(object);
        CALL(0x1065109bu,u32,u32,u32)(object,1); /* Measure before centering. */
        CALL(0x10739a7du,u32,u32,u32)(object,(u32)battery_painter);
        CALL(0x10635cebu,u32,u32,u32)(0xb202ce28u,object);
    }
    u32 orientation=z72_lcd_live_orientation();
    if (created || rebound || object!=battery_text_object || battery_percent!=battery_text_value ||
        orientation!=battery_text_orientation ||
        !WORD(object+0x28)) {
        char text[8];
        CALL(0x103fa101u,u32,char *,const char *,u32)(text,"%d%%",battery_percent);
        CALL(0x10636a07u,void,const char *,u32,u32)(text,BATTERY_LABEL_SLOT,BYTE(0xb181dc42u));
        CALL(0x106361c9u,u32,u32,u32,u32)(object,BATTERY_LABEL_SLOT,2);
        CALL(0x106361b7u,u32,u32,u32)(object,1);
        WORD(object+0x44)=1;
        CALL(0x1063618bu,void,u32,u32)(0xb202ce28u,1);
        battery_text_object=object;
        battery_text_value=battery_percent;
        battery_text_orientation=orientation;
        return 1;
    }
    return 0;
}

int battery_queue_live_draw(void)
{
    return gui_depth==1 && battery_update(previous_output);
}

void battery_before_live(void)
{
    if (++gui_depth==1) {
        previous_output=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
        if (battery_text_object && previous_output==Z72_LCD_OUTPUT && !BYTE(DISPLAY_SCENE) &&
            !BYTE(0xb1821b18u) && !WORD(0xb181dabcu))
            clear_old_layout(z72_lcd_live_orientation());
        battery_prepare();
    }
}

void battery_after_live(void)
{
    if (battery_queue_live_draw() && CALL(0x1052273fu,u32,void)() && !z72_display_work_pending())
        z72_overlay_present();
    --gui_depth;
}

/* Only the graphics task uses this descriptor, during the synchronous native
 * text packet emitted by battery_painter. Measurement uses the stock matrix. */
static const volatile unsigned short *text_descriptor;
static u32 text_orientation;
static int fixed_product(int a,int b) { return (int)(((long long)a*b)>>16); }

static u32 render_text(u32 *context,void *options,const int *origin,void *metrics,void *bounds)
{
    u32 (*render)(u32 *,void *,const int *,void *,void *)=
        CALL(Z72_FONT_RENDER,u32,u32 *,void *,const int *,void *,void *);
    u32 *m=context+0x34/4;
    if (!origin || metrics || bounds || !m[0] || !m[4] || m[0]>131072u || m[4]>131072u || m[1] || m[3])
        return render(context,options,origin,metrics,bounds);
    const volatile unsigned short *desc=text_descriptor;
    int w=fixed_product(desc[0xac/2] ? desc[0xac/2] : desc[8/2],m[0]);
    int h=fixed_product(desc[0xae/2] ? desc[0xae/2] : desc[0xa/2],m[4]);
    if (w<=0 || w>720 || h<=0 || h>480) return render(context,options,origin,metrics,bounds);
    int scale=49152; /* Start at 75%, then fit the native glyphs in the 44x18 inset. */
    while (w*scale>44*65536 || h*scale>18*65536) scale-=1024;
    int x=(int)((u32)fixed_product(origin[0],m[0])+m[2])>>16;
    int y=480-((int)((u32)fixed_product(origin[1],m[4])+m[5])>>16);
    if (x<0 || x>=720 || y<0 || y>480) return render(context,options,origin,metrics,bounds);
    u32 saved[7];
    for (u32 i=0;i<7;++i) saved[i]=m[i];
    struct z72_lcd_box box=battery_box(text_orientation);
    int left=box.x+32-w*scale/(2*65536),baseline=box.y+16+h*scale/(2*65536);
    int tx=left*65536-x*scale+fixed_product(saved[2],scale);
    int ty=baseline*65536+(Z72_LCD_HEIGHT-y)*scale-fixed_product(saved[5],scale);
    z72_lcd_font_transform(m,text_orientation,fixed_product(saved[0],scale),
                          fixed_product(saved[4],scale),tx,ty);
    u32 result=render(context,options,origin,metrics,bounds);
    for (u32 i=0;i<7;++i) m[i]=saved[i];
    return result;
}

u32 battery_draw(volatile u32 *message)
{
    if (!__atomic_load_n(&battery_painting,__ATOMIC_ACQUIRE) ||
        (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=Z72_LCD_OUTPUT || BYTE(Z72_GRAPHICS_TARGET)!=2) return 0;
    u32 desc=z72_graphics_text_descriptor(message);
    if (!desc) return 0;
    text_descriptor=(const volatile unsigned short *)desc;
    text_orientation=z72_lcd_live_orientation();
    return z72_graphics_render_text(message,desc,render_text,0);
}
