/* SPDX-License-Identifier: MIT */
#include "graphics.h"
#include "features.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
enum { GRAPHICS_TASK=0xb1d413a8u, GRAPHICS_NATIVE=0x1054ba99u,
       FONT_CONTEXT=0xb1808c1cu, FONT_TABLE=0x120687d4u, TEXT_COMPLETE=0x106b5be3u };

static u32 draw_count,content_count;
static u32 (*draw[Z72_FEATURE_COUNT])(volatile u32 *);
static u32 (*content[Z72_FEATURE_COUNT])(volatile u32 *);
static u32 (*lcd_layout)(volatile u32 *);
static int (*lcd_backdrop_clear)(const short rect[4]);
static const struct z72_lcd_overlay_layout *overlay_layout;

void z72_graphics_bind_lcd_backdrop(int (*clear)(const short rect[4]))
{
    __atomic_store_n(&lcd_backdrop_clear,clear,__ATOMIC_RELEASE);
}

int z72_graphics_clear_lcd_backdrop(const short rect[4])
{
    int (*clear)(const short *)=__atomic_load_n(&lcd_backdrop_clear,__ATOMIC_ACQUIRE);
    return clear && clear(rect);
}

const struct z72_lcd_overlay_layout *z72_graphics_overlay_layout(void)
{
    return __atomic_load_n(&overlay_layout,__ATOMIC_ACQUIRE);
}

const struct z72_lcd_overlay_layout *z72_graphics_overlay_exchange(const struct z72_lcd_overlay_layout *layout)
{
    return __atomic_exchange_n(&overlay_layout,layout,__ATOMIC_ACQ_REL);
}

void z72_graphics_native(volatile u32 *message)
{
    ((void (*)(volatile u32 *))GRAPHICS_NATIVE)(message);
}

void z72_graphics_defer_completion(u32 command,u32 result)
{
    (void)command;(void)result;
}

static int draw_content_from(u32 first,volatile u32 *message)
{
    for (u32 i=first;i<content_count;++i)
        if (content[i](message)) return 1;
    z72_graphics_native(message);
    return 0;
}

void z72_graphics_draw_content(volatile u32 *message)
{
    draw_content_from(0,message);
}

int z72_graphics_draw_content_after(u32 (*handler)(volatile u32 *),volatile u32 *message)
{
    u32 first=0;
    while (first<content_count && content[first]!=handler) ++first;
    return draw_content_from(first+1u,message);
}

static void dispatch(volatile u32 *message)
{
    /* Preserve registry order and first-consumer semantics on every packet. */
    for (u32 i=0;i<draw_count;++i)
        if (draw[i](message)) return;
    if (!lcd_layout || !lcd_layout(message)) z72_graphics_draw_content(message);
}

int z72_graphics_prepare(void)
{
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->handle_draw) draw[draw_count++]=feature->handle_draw;
        if (feature->draw_content) content[content_count++]=feature->draw_content;
        if (feature->layout_draw) {
            if (lcd_layout) return 0;
            lcd_layout=feature->layout_draw;
        }
    }
    return (!draw_count && !content_count && !lcd_layout) ||
        (WORD(GRAPHICS_TASK+4)==0x103d3d79u && WORD(GRAPHICS_TASK+0x24)==GRAPHICS_NATIVE);
}

void z72_graphics_publish(void)
{
    if (draw_count || content_count || lcd_layout)
        __atomic_store_n(&WORD(GRAPHICS_TASK+0x24),(u32)dispatch,__ATOMIC_RELEASE);
}

static int in_ram(u32 address,u32 bytes)
{
    return address>=0xb1800000u && address<=0xc0000000u-bytes && !(address&3u);
}

u32 z72_graphics_text_descriptor(const volatile u32 *message)
{
    u32 command=message[4]-Z72_GRAPHICS_FAMILY;
    if ((command!=0x34 && command!=0x37 && command!=0x38) || message[3]!=TEXT_COMPLETE ||
        !in_ram(message[5],command==0x38 ? 12u : 8u)) return 0;
    u32 descriptor=WORD(message[5]),context=WORD(FONT_CONTEXT);
    if (!in_ram(descriptor,0xb0) || !in_ram(context,0x4604) ||
        WORD(descriptor+0x94)!=context || WORD(context+0x45b4)!=FONT_TABLE ||
        WORD(FONT_TABLE+0x1c)!=Z72_FONT_RENDER) return 0;
    return descriptor;
}

u32 z72_graphics_render_text(volatile u32 *message,u32 descriptor,
                            z72_font_painter painter,int no_background)
{
    u32 context=WORD(descriptor+0x94);
    u32 table[8],local[7];
    for (u32 i=0;i<8;++i) table[i]=WORD(FONT_TABLE+4*i);
    for (u32 i=0;i<7;++i) local[i]=message[i];
    table[7]=(u32)painter;
    local[3]=(u32)z72_graphics_defer_completion;
    u32 background=no_background ? WORD(descriptor+0x2c) : 0;
    if (background) WORD(descriptor+0x2c)=0;
    WORD(context+0x45b4)=(u32)table;
    z72_graphics_native(local);
    WORD(context+0x45b4)=FONT_TABLE;
    if (background) WORD(descriptor+0x2c)=background;
    message[6]=local[6];
    ((void (*)(u32,u32))TEXT_COMPLETE)(0x42010063u,local[6]);
    return 1;
}
