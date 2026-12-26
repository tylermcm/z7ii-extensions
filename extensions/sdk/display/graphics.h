/* SPDX-License-Identifier: MIT */
#ifndef Z72_GRAPHICS_H
#define Z72_GRAPHICS_H
#include "z72.h"

enum {
    Z72_GRAPHICS_FAMILY=0x42010000u, Z72_GRAPHICS_CODE_COUNT=0x63u,
    Z72_GRAPHICS_TARGET=0xb1808becu, Z72_GRAPHICS_COMPLETE=0x105a8b17u,
    Z72_FONT_RENDER=0x10781afdu
};

typedef z72_u32 (*z72_font_painter)(z72_u32 *,void *,const int *,void *,void *);

int z72_graphics_prepare(void);
void z72_graphics_publish(void);
void z72_graphics_native(volatile z72_u32 *message);
void z72_graphics_draw_content(volatile z72_u32 *message);
/* Continue a clear from its current content handler. Reports whether another
 * handler painted it or the native renderer processed it alone. */
int z72_graphics_draw_content_after(z72_u32 (*handler)(volatile z72_u32 *),volatile z72_u32 *message);

/* Let the backdrop owner handle a native LCD clear before the next widget paints. */
void z72_graphics_bind_lcd_backdrop(int (*clear)(const short rect[4]));
int z72_graphics_clear_lcd_backdrop(const short rect[4]);

/* A synchronous GUI painter can supply its own placement for a group of
 * LCD graphics commands. The portrait dispatcher consumes only that scope. */
struct z72_lcd_overlay_layout { z72_u32 orientation; int dx,dy; };
const struct z72_lcd_overlay_layout *z72_graphics_overlay_layout(void);
const struct z72_lcd_overlay_layout *z72_graphics_overlay_exchange(const struct z72_lcd_overlay_layout *layout);
__attribute__((visibility("hidden"))) void z72_graphics_defer_completion(z72_u32 command,z72_u32 result);

/* These operations run inside one synchronous graphics task dispatch. */
z72_u32 z72_graphics_text_descriptor(const volatile z72_u32 *message);
z72_u32 z72_graphics_render_text(volatile z72_u32 *message,z72_u32 descriptor,
                                 z72_font_painter painter,int no_background);

#endif
