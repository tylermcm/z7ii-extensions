/* SPDX-License-Identifier: MIT */
#include "histogram.h"
#include "display_state.h"
#include "inline_call.h"
#include "lcd_orientation.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { PLOT_X=212, PLOT_Y=Z72_LCD_PORTRAIT_HISTOGRAM_TOP, PLOT_W=200, PLOT_H=Z72_LCD_PORTRAIT_HISTOGRAM_HEIGHT };
static u32 last_plot_orientation;
static int painter_installed;

static u32 histogram_lcd_ready(void)
{
    if ((WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=Z72_LCD_OUTPUT || z72_active_photo_output()!=Z72_LCD_OUTPUT ||
        !WORD(0xb181d384u)) return 0;
    const unsigned short *size=CALL(0x10635147u,const unsigned short *,u32)(0);
    return size[0]==Z72_LCD_WIDTH && size[1]==Z72_LCD_HEIGHT;
}

u32 histogram_lcd_orientation(void)
{
    u32 orientation=z72_lcd_live_orientation();
    return orientation && histogram_lcd_ready() ? orientation : 0;
}

static void histogram_rectangle(struct z72_lcd_box box,u32 orientation,u32 color)
{
    if (orientation==Z72_LCD_INVERTED) {
        /* The native primary LCD histogram sits at (475, 269). */
        box.x+=475-PLOT_X;
        box.y+=269-PLOT_Y;
    }
    struct z72_lcd_box dest=z72_lcd_rotate_box(box,orientation);
    short rect[4]={dest.x,dest.y,dest.x+dest.w,dest.y+dest.h};
    CALL(0x10528f2du,void,const short *,u32,u32)(rect,color,0);
}

void histogram_clear_rotated(u32 orientation,int live)
{
    if (!last_plot_orientation || last_plot_orientation==orientation ||
        !histogram_lcd_ready() || z72_display_work_pending()) return;
    if (live) {
        histogram_rectangle((struct z72_lcd_box){PLOT_X,PLOT_Y,PLOT_W,PLOT_H},last_plot_orientation,0x2ed);
        CALL(0x10637aa9u,void,u32)(0);
        CALL(0x10554cf9u,void,void)();
    }
    last_plot_orientation=0;
}

static struct z72_lcd_box waveform_box(u32 orientation)
{
    if (orientation) return (struct z72_lcd_box){PLOT_X,PLOT_Y,PLOT_W,PLOT_H};

    /* Use the same context and geometry table as the native painter. */
    u32 context=CALL(0x10620b9du,u32,void)();
    u32 table=WORD(0x1094aaa4u);
    if (context>3u || table!=0xb181f8acu || WORD(table+0x2cu)!=HISTOGRAM_CONTROL)
        return (struct z72_lcd_box){0};
    const short *rect=(const short *)(HISTOGRAM_CONTROL+4u+8u*context);
    struct z72_lcd_box box={rect[0],rect[1],rect[2]-rect[0],rect[3]-rect[1]};
    const unsigned short *size=CALL(0x10635147u,const unsigned short *,u32)(0);
    if (box.x<0 || box.y<0 || box.w<WAVEFORM_COLUMNS+2 || box.h<WAVEFORM_LEVELS+2 ||
        rect[2]>size[0] || rect[3]>size[1]) return (struct z72_lcd_box){0};
    return box;
}

static u32 trace_ink(unsigned density)
{
    return density>=4 ? 1 : density>=2 ? 0x2d7 : density ? 0x2d9 : 0;
}

static int draw_waveform(u32 orientation)
{
    enum waveform_view view=histogram_waveform_view();
    if (!view) return 0;
    u32 output=z72_active_live_output();
    if (!output) return 0;
    /* The GUI owns this copy after the producer releases its lock. */
    static waveform_plot plot;
    int have_sample=waveform_copy(plot,output,orientation,view);
    struct z72_lcd_box box=waveform_box(orientation);
    if (!box.w || z72_active_live_output()!=output || histogram_waveform_view()!=view ||
        histogram_lcd_orientation()!=orientation) return 0;

    histogram_rectangle(box,orientation,0x2f4);
    for (int line=0;line<=4;++line) {
        int y=box.y+(box.h-1)*line/4;
        histogram_rectangle((struct z72_lcd_box){box.x,y,box.w,1},orientation,0x2da);
    }
    histogram_rectangle((struct z72_lcd_box){box.x,box.y,1,box.h},orientation,0x2d9);
    histogram_rectangle((struct z72_lcd_box){box.x+box.w-1,box.y,1,box.h},orientation,0x2d9);
    /* Keep the selected graph visible through gaps in live-frame sampling. */
    for (int row=0;have_sample && row<WAVEFORM_LEVELS;++row) {
        int y0=box.y+1+(WAVEFORM_LEVELS-1-row)*(box.h-2)/WAVEFORM_LEVELS;
        int y1=box.y+1+(WAVEFORM_LEVELS-row)*(box.h-2)/WAVEFORM_LEVELS;
        for (int col=0;col<WAVEFORM_COLUMNS;) {
            int start=col++;
            u32 ink=trace_ink(plot[row][start]);
            while (col<WAVEFORM_COLUMNS && trace_ink(plot[row][col])==ink) ++col;
            if (ink) {
                int x0=box.x+1+start*(box.w-2)/WAVEFORM_COLUMNS;
                int x1=box.x+1+col*(box.w-2)/WAVEFORM_COLUMNS;
                histogram_rectangle((struct z72_lcd_box){x0,y0,x1-x0,y1-y0},orientation,ink);
            }
        }
    }
    CALL(0x10637aa9u,void,u32)(BYTE(0xb181da91u)==1);
    if (orientation) last_plot_orientation=orientation;
    return 1;
}

static const struct z72_inline_site paint_site={
    .site=0x10521c38u,.original=0x5fffe92du,.continuation=0x46054c16u,.island=0x100fff58u
};

__attribute__((naked,noinline,aligned(4))) static u32 native_histogram(u32 object,u32 next,u32 c,u32 d)
{
    __asm__ volatile("push.w {r0-r12,lr}\n ldr.w pc,[pc,#0]\n .word 0x10521c3d");
}

static u32 paint_waveform(u32 object,u32 next,u32 c,u32 d)
{
    if (WORD(object+0x28u) && draw_waveform(0)) return 1;
    return native_histogram(object,next,c,d);
}

int waveform_painter_install(void)
{
    if (!painter_installed)
        painter_installed=z72_inline_entry_install(&paint_site,(u32)paint_waveform)==Z72_INLINE_READY;
    return painter_installed;
}

__attribute__((target("hwdiv")))
u32 histogram_draw_rotated(u32 orientation)
{
    if (draw_waveform(orientation)) return 1;
    u32 scale=WORD(HISTOGRAM_STATE+0x34);
    if (!scale || !BYTE(HISTOGRAM_STATE+0x10) || histogram_lcd_orientation()!=orientation)
        return 0;
    histogram_rectangle((struct z72_lcd_box){PLOT_X,PLOT_Y,PLOT_W,PLOT_H},orientation,0x2f4);
    for (int x=50;x<PLOT_W;x+=50)
        histogram_rectangle((struct z72_lcd_box){PLOT_X+x,PLOT_Y,2,PLOT_H},orientation,0x2da);

    /* The native LCD graph groups its 256 input bins into 100 columns. */
    u32 index=0;
    int run_start=0,run_height=0;
    for (int column=0;column<PLOT_W/2;++column) {
        u32 count=2+(!(column&1) || column%9==0);
        u32 peak=0;
        for (u32 i=0;i<count;++i) {
            u32 bin=WORD(HISTOGRAM_BINS+4*index++);
            if (bin>peak) peak=bin;
        }
        u32 divisor=scale;
        if (divisor>0xffffffffu/PLOT_H) { divisor>>=7; peak>>=7; }
        int height=peak>=divisor ? PLOT_H : (int)(peak*PLOT_H/divisor);
        /* Adjacent columns of equal height have the same pixels. Submit one
         * wider rectangle without changing sampling, scale or refresh rate. */
        if (height!=run_height) {
            if (run_height)
                histogram_rectangle((struct z72_lcd_box){PLOT_X+2*run_start,PLOT_Y+PLOT_H-run_height,
                    2*(column-run_start),run_height},orientation,1);
            run_start=column;
            run_height=height;
        }
    }
    if (run_height)
        histogram_rectangle((struct z72_lcd_box){PLOT_X+2*run_start,PLOT_Y+PLOT_H-run_height,
            PLOT_W-2*run_start,run_height},orientation,1);
    histogram_rectangle((struct z72_lcd_box){PLOT_X,PLOT_Y,PLOT_W,1},orientation,0x2d9);
    histogram_rectangle((struct z72_lcd_box){PLOT_X,PLOT_Y+PLOT_H-1,PLOT_W,1},orientation,0x2d9);
    histogram_rectangle((struct z72_lcd_box){PLOT_X,PLOT_Y,1,PLOT_H},orientation,0x2d9);
    histogram_rectangle((struct z72_lcd_box){PLOT_X+PLOT_W-1,PLOT_Y,1,PLOT_H},orientation,0x2d9);
    CALL(0x10637aa9u,void,u32)(0);
    last_plot_orientation=orientation;
    return 1;
}
