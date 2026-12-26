/* SPDX-License-Identifier: MIT */
#include "guides.h"
#include "display_state.h"
#include "lcd_presets.h"
#include "extension_settings.h"
#include "custom_menu.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
static u32 selected_style;
static u32 startup_refresh,output_before;

static int valid(u32 style) { return grid_is_lines(style) || grid_is_guide(style); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("GRIDDEV",0x31445247u,valid);

u32 grid_style(void) { return __atomic_load_n(&selected_style,__ATOMIC_ACQUIRE); }

int grid_save(u32 style)
{
    if (!extension_settings_save(&config,style)) return 0;
    __atomic_store_n(&selected_style,style,__ATOMIC_RELEASE);
    z72_custom_menu_stock_values(); /* d13 value: picks and Reset custom settings */
    return 1;
}

static void restore(void)
{
    int saved=extension_settings_select(&config);
    u32 style=GRID_OFF;
    /* Guides are drawn by the module with Nikon's line grid off, so they do
     * not depend on the d12 switch. */
    if (saved>0 && grid_is_guide((u32)saved)) {
        __atomic_store_n(&selected_style,(u32)saved,__ATOMIC_RELEASE);
        startup_refresh=0;
        return;
    }
    /* d12 is the camera's persistent visibility switch. Without a saved
     * custom style, preserve its ordinary 4x4 grid when it is enabled. */
    if (CALL(0x1063c7d5u,u32,u32)(0x112d)==1)
        style=saved>GRID_OFF ? (u32)saved : GRID_FOUR;
    __atomic_store_n(&selected_style,style,__ATOMIC_RELEASE);
    startup_refresh=style>GRID_FOUR;
}

/* The packet already contains the stock viewport, clipping and line color.
 * Only move its interior lines. The rectangle endpoints remain unchanged,
 * making repeated processing of a queued packet idempotent.
 */
static z72_u32 grid_transform(void *descriptor,z72_u32 style)
{
    unsigned char *p=descriptor;
    unsigned short *v=descriptor;
    if(style==GRID_OFF || !grid_is_lines(style)) return 0;
    if(style==GRID_FOUR && p[0x12]==3 && p[0x1e]==3) return 0;
    z72_u32 x=v[0x14/2], y=v[0x22/2];
    z72_u32 right=v[0x18/2], bottom=v[0x26/2];
    if(right<=x || bottom<=y || v[0x1a/2]<v[0x16/2] || v[0x24/2]<v[0x20/2]) return 0;
    z72_u32 width=right-x, height=bottom-y;
    z72_u32 horizontal_thickness=v[0x1a/2]-v[0x16/2];
    z72_u32 vertical_thickness=v[0x24/2]-v[0x20/2];
    if(width<8 || height<8) return 0;
    z72_u32 first_x,first_y,step_x,step_y,lines;
    if(style==GRID_FOUR) {
        first_x=((width+4)/8)*2;
        first_y=((height+4)/8)*2;
        step_x=first_x; step_y=first_y; lines=3;
    } else if(style==GRID_SIX) {
        /* Sixths: five lines, rounded to even pixels like 4x4. */
        first_x=((width+6)/12)*2;
        first_y=((height+6)/12)*2;
        step_x=first_x; step_y=first_y; lines=5;
    } else if(style==GRID_TWO) {
        /* Round the midpoint to the nearest even pixel, as for other styles. */
        first_x=((width+2)/4)*2;
        first_y=((height+2)/4)*2;
        step_x=first_x; step_y=first_y; lines=1;
    } else {
        if(style==GRID_THIRDS) {
            first_x=((width+3)/6)*2;
            first_y=((height+3)/6)*2;
        } else {
            /* 25033 / 65536 approximates 0.381966; round to even pixels. */
            first_x=((width*25033u+65536u)>>17)*2;
            first_y=((height*25033u+65536u)>>17)*2;
        }
        step_x=(width-2*first_x)&~1u;
        step_y=(height-2*first_y)&~1u;
        lines=2;
    }
    if(x+first_x+vertical_thickness>right || y+first_y+horizontal_thickness>bottom)
        return 0;
    v[0x16/2]=(unsigned short)(y+first_y);
    v[0x1a/2]=(unsigned short)(y+first_y+horizontal_thickness);
    v[0x20/2]=(unsigned short)(x+first_x);
    v[0x24/2]=(unsigned short)(x+first_x+vertical_thickness);
    v[0x10/2]=(unsigned short)step_y;
    v[0x1c/2]=(unsigned short)step_x;
    p[0x12]=(unsigned char)lines;
    p[0x1e]=(unsigned char)lines;
    return 1;
}


static int ram(u32 address,u32 size)
{
    return !(address&3u) && address>=0xb0000000u && address<=0xc0000000u-size;
}

static void observe_packet(enum z72_display_channel channel,void *message)
{
    if (!ram((u32)message,24)) return;
    u32 command=0x42061004u;
    if (channel==Z72_DISPLAY_SECONDARY) {
        u32 mode=Z72_DISPLAY_BYTE(0xb180854cu);
        if (mode>1) return;
        command=mode ? 0x42062004u : 0x42060004u;
    }
    const u32 *msg=message;
    if ((msg[4]!=command && msg[4]!=command+1) || !ram(msg[5],8)) return;
    const u32 *batch=(const u32 *)msg[5];
    const u32 count=batch[0];
    if (!count || count>5 || !ram(batch[1],count*8)) return;
    const u32 *entries=(const u32 *)batch[1];
    u32 style=grid_style();
    if (channel==Z72_DISPLAY_SECONDARY &&
        z72_settled_output()==(command==0x42062004u ? Z72_EVF_OUTPUT : Z72_LCD_OUTPUT)) {
        u32 local=z72_lcd_grid_style(z72_lcd_preset_overlays());
        if (local!=Z72_LCD_GRID_FOLLOW) style=local;
    }
    for (u32 i=0;i<count;++i) {
        if ((entries[2*i]&255u)==4 && ram(entries[2*i+1],48))
            grid_transform((void *)entries[2*i+1],style);
    }
}

static void before_live(void)
{
    output_before=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS);
    grid_guides_update();
}

/* Each output owns its layer 4. Restore the native style on that same
 * output when the user changes to a page that follows d12. */
static int update_preset_grid(void)
{
    static struct layer { u32 style,origin,size; } layers[2]={
        {.style=Z72_LCD_GRID_FOLLOW},{.style=Z72_LCD_GRID_FOLLOW}
    };
    u32 output=z72_settled_output();
    if (!output || (output_before&7u)!=output ||
        output_before!=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)) return 0;
    struct layer *last=&layers[output==Z72_EVF_OUTPUT];
    u32 style=z72_lcd_grid_style(z72_lcd_preset_overlays());
    int owned=style!=Z72_LCD_GRID_FOLLOW;
    if (!owned && last->style==style) return 0;
    u32 origin=Z72_DISPLAY_WORD(0xb23cd1d0u),size=Z72_DISPLAY_WORD(0xb23cd1d4u);
    u32 enabled=owned ? style!=GRID_OFF : CALL(0x1063c7d5u,u32,u32)(0x112d)==1;
    u32 visible=!!CALL(0x10636669u,u32,u32,u32)(output,4);
    if (enabled!=visible || (enabled && (last->style!=style || last->origin!=origin || last->size!=size))) {
        if (CALL(0x10631947u,u32,void)()!=output || CALL(0x106316d5u,u32,void)()!=output ||
            z72_settled_output()!=output || z72_display_work_pending() ||
            !CALL(0x105afeebu,u32,void)() || CALL(0x106200e7u,u32,void)() ||
            CALL(0x1061dd6du,u32,u32)(0x2b) || CALL(0x1061dd6du,u32,u32)(0x89) ||
            (enabled && !CALL(0x105afe6du,u32,u32)(output==Z72_LCD_OUTPUT ? 0u : 2u)) ||
            (enabled!=visible && !CALL(0x1063644bu,u32,u32,u32,u32)(output,4,enabled))) return owned;
    }
    last->style=style; last->origin=origin; last->size=size;
    return owned;
}

static void after_live(void)
{
    if (update_preset_grid()) return;
    if (!startup_refresh || output_before!=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)) return;
    const u32 output=z72_active_photo_output();
    if (!output) return;
    if (grid_style()<=GRID_FOUR || !grid_is_lines(grid_style())) {
        startup_refresh=0;
        return;
    }
    /* Refresh the already visible stock layer once the eye sensor has
     * settled. A busy or failed registration is retried on a later GUI pass. */
    if (Z72_DISPLAY_BYTE(0xb180854cu)!=(output==Z72_EVF_OUTPUT) ||
        CALL(0x10631947u,u32,void)()!=output || CALL(0x106316d5u,u32,void)()!=output ||
        Z72_DISPLAY_WORD(0xb1d17df0u) || z72_display_work_pending() ||
        CALL(0x106200e7u,u32,void)() || !CALL(0x105b0105u,u32,void)()) return;
    if (!CALL(0x10636669u,u32,u32,u32)(output,4) ||
        CALL(0x105afe6du,u32,u32)(output==Z72_LCD_OUTPUT ? 0u : 2u))
        startup_refresh=0;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_framing_grid={
    .resources=&grid_resources,.prepare_hooks=grid_menu_prepare,.install_hooks=grid_menu_publish,
    .load_settings=restore,.before_display_packet=observe_packet,.update_live=before_live,.after_live=after_live,
    .draw_content=grid_guide_draw,.reset_custom=grid_guides_reset
};
