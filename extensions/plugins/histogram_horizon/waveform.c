/* SPDX-License-Identifier: MIT */
#include "histogram.h"
#include "display_state.h"
#include "live_frame.h"
#include "lcd_orientation.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    PAGE_TABLE=0xb2b74000u, SAMPLE_ROWS=64, SAMPLE_INTERVAL=100, SAMPLE_MAX_AGE=400
};

static waveform_plot samples;
static u32 sample_lock,sample_tick,sample_output,sample_orientation;
static enum waveform_view sample_view;

static int uncached_span(u32 address,u32 size)
{
    if (address<0x40000000u || address>0xffffffffu-size) return 0;
    for (u32 section=address>>20;section<=(address+size-1u)>>20;++section) {
        u32 entry=WORD(PAGE_TABLE+4u*section)^(section<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return 1;
}

static unsigned level(unsigned y)
{
    if (y<=16) return 0;
    if (y>=235) return WAVEFORM_LEVELS-1;
    return (y-16)*(WAVEFORM_LEVELS-1)/219;
}

static void sample_frame(u32 frame,u32 output,u32 orientation,enum waveform_view view,u32 now)
{
    const u32 root=output==Z72_LCD_OUTPUT ? 0xb1d697dcu : 0xb1d6ad3cu;
    const u32 slot=frame-root-0xf8u;
    if (slot>=8u*0x88u || slot%0x88u || WORD(frame)!=1 || HALF(frame+4)!=2 ||
        WORD(frame+0x84u)!=0x102637c3u) return;

    const u32 pitch=HALF(frame+6),width=HALF(frame+0xe),height=HALF(frame+0x10);
    const u32 left=HALF(frame+0x12),top=HALF(frame+0x14),rows=HALF(frame+0xc);
    const u32 y=WORD(frame+0x18),uv=WORD(frame+0x1c);
    if (width<WAVEFORM_COLUMNS || height<SAMPLE_ROWS || pitch>4096 || rows>4096 ||
        left+width>HALF(frame+0xa) || left+width>pitch || top+height>rows ||
        uv<=y || uv-y<pitch*rows || !uncached_span(y,pitch*rows)) return;

    for (u32 row=0;row<WAVEFORM_LEVELS;++row)
        for (u32 col=0;col<WAVEFORM_COLUMNS;++col) samples[row][col]=0;
    const volatile unsigned char *luma=(const volatile unsigned char *)(y+top*pitch+left);
    int across=1,down=(int)pitch;
    u32 columns=width,lines=height;
    if (orientation==Z72_LCD_LEFT || orientation==Z72_LCD_RIGHT) {
        columns=height;
        lines=width;
        across=orientation==Z72_LCD_LEFT ? (int)pitch : -(int)pitch;
        down=orientation==Z72_LCD_LEFT ? -1 : 1;
        luma+=orientation==Z72_LCD_LEFT ? width-1 : (height-1)*pitch;
    } else if (orientation==Z72_LCD_INVERTED) {
        across=-1;
        down=-(int)pitch;
        luma+=(height-1)*pitch+width-1;
    }
    for (u32 row=0;row<SAMPLE_ROWS;++row) {
        const volatile unsigned char *line=luma+down*(int)((2*row+1)*lines/(2*SAMPLE_ROWS));
        for (u32 col=0;col<WAVEFORM_COLUMNS;++col) {
            int offset=across*(int)((2*col+1)*columns/(2*WAVEFORM_COLUMNS));
            ++samples[level(line[offset])][col];
        }
    }
    sample_output=output;
    sample_orientation=orientation;
    sample_view=view;
    sample_tick=now;
}

void waveform_observe_frame(u32 route,u32 frame)
{
    if (route==0 || route==2) {
        enum waveform_view view=histogram_waveform_view();
        u32 output=route==0 ? Z72_LCD_OUTPUT : Z72_EVF_OUTPUT;
        if (view && z72_active_live_output()==output &&
            !__atomic_exchange_n(&sample_lock,1,__ATOMIC_ACQUIRE)) {
            u32 now=CALL(0x1062e59du,u32,void)();
            u32 orientation=view==WAVEFORM_PHOTO && output==Z72_LCD_OUTPUT ? histogram_lcd_orientation() : 0;
            if (now && (output!=sample_output || orientation!=sample_orientation || view!=sample_view ||
                        now-sample_tick>=SAMPLE_INTERVAL))
                sample_frame(frame,output,orientation,view,now);
            __atomic_store_n(&sample_lock,0,__ATOMIC_RELEASE);
        }
    }
}

int waveform_install(void)
{
    return z72_live_frame_install()==Z72_INLINE_READY && waveform_painter_install();
}

int waveform_copy(waveform_plot plot,u32 output,u32 orientation,enum waveform_view view)
{
    if (__atomic_exchange_n(&sample_lock,1,__ATOMIC_ACQUIRE)) return 0;
    u32 now=CALL(0x1062e59du,u32,void)();
    int fresh=sample_tick && sample_output==output && sample_orientation==orientation && sample_view==view &&
              now-sample_tick<=SAMPLE_MAX_AGE;
    if (fresh) CALL(0x10360f44u,void,void *,const void *,u32)(plot,samples,sizeof(samples));
    __atomic_store_n(&sample_lock,0,__ATOMIC_RELEASE);
    return fresh;
}
