/* SPDX-License-Identifier: MIT */
#include "guides.h"
#include "diagnostics.h"
#include "display_state.h"
#include "inline_call.h"
#include "lcd_presets.h"
#include "live_draw.h"
#include "extension_settings.h"
#include "custom_menu.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
static u32 selected_style;
static u32 startup_refresh,output_before;

/* Native refresh and viewport updates both read d12 for layer 4. */
static const struct z72_inline_site grid_sites[]={
    {.site=0x105b0112u,.original=0xfb5ff08cu,.continuation=0xd1082801u,.island=0x100ffb58u},
    {.site=0x105b0194u,.original=0xfb1ef08cu,.continuation=0xf06f4605u,.island=0x100ffb68u},
    {.site=0x105b02a0u,.original=0xfa98f08cu,.continuation=0xd11d2801u,.island=0x100ffb70u},
    {.site=0x105b02e6u,.original=0xfa75f08cu,.continuation=0xd10c2801u,.island=0x100ffb78u},
};
enum { GRID_HOOK_COUNT=sizeof(grid_sites)/sizeof(grid_sites[0]) };
static enum z72_inline_result grid_hooks[GRID_HOOK_COUNT];
static const struct z72_inline_site lcd_refresh_site={
    .site=0x104e188eu,.original=0xfc79f0ceu,.continuation=0xfceff045u,.island=0x100ffb00u
};
static enum z72_inline_result lcd_refresh_hook;
static u32 evf_overrides,evf_viewport_blocks,evf_repairs,evf_layer_state,evf_retry_after;

static int custom_lcd_grid(void)
{
    return z72_lcd_photo_grid_style()!=Z72_LCD_NATIVE && !CALL(0x10632495u,u32,void)();
}

static void refresh_grid(void)
{
    /* The periodic refresh can also hide layer 4 on a snapshot change,
     * even with d12 suppressed. The custom LCD path updates it after draw. */
    if (!custom_lcd_grid()) CALL(0x105b0185u,void,void)();
}

static u32 effective_grid_property(u32 property,int viewport)
{
    if (property==0x112d && lcd_refresh_hook==Z72_INLINE_READY && custom_lcd_grid()) return 0;
    u32 native=CALL(0x1063c7d5u,u32,u32)(property);
    if (property!=0x112d || !z72_live_photo_ready() || z72_settled_output()!=Z72_EVF_OUTPUT) return native;
    u32 style=z72_lcd_grid_style(z72_lcd_preset_overlays());
    u32 enabled=style!=GRID_OFF;
    if (style==Z72_LCD_GRID_FOLLOW || enabled==native || CALL(0x10632495u,u32,void)()) return native;
    __atomic_fetch_add(&evf_overrides,1,__ATOMIC_RELAXED);
    if (viewport && !enabled) __atomic_fetch_add(&evf_viewport_blocks,1,__ATOMIC_RELAXED);
    return enabled;
}

static u32 grid_property(u32 property) { return effective_grid_property(property,0); }
static u32 viewport_grid_property(u32 property) { return effective_grid_property(property,1); }

static int valid(u32 style) { return grid_is_lines(style) || grid_is_guide(style); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("GRIDDEV",0x31445247u,valid);

u32 grid_style(void) { return __atomic_load_n(&selected_style,__ATOMIC_ACQUIRE); }

u32 z72_lcd_default_grid(void)
{
    /* A drawn guide has no line style for the preview. */
    const u32 style=grid_style();
    return CALL(0x1063c7d5u,u32,u32)(0x112d)==1 && grid_is_lines(style) ? style : GRID_OFF;
}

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

/* Round line positions to even pixels for both forms of the grid. */
struct spacing { unsigned short first,step,lines; };
static struct spacing spacing(u32 span,u32 style)
{
    if (style==GRID_FOUR || style==GRID_TWO) {
        u32 step=style==GRID_FOUR ? ((span+4)/8)*2 : ((span+2)/4)*2;
        return (struct spacing){step,step,style==GRID_FOUR ? 3 : 1};
    }
    if (style==GRID_SIX) {
        u32 step=((span+6)/12)*2; /* Sixths: five lines. */
        return (struct spacing){step,step,5};
    }
    u32 first=style==GRID_THIRDS ? ((span+3)/6)*2 : ((span*25033u+65536u)>>17)*2;
    return (struct spacing){first,(span-2*first)&~1u,2};
}

/* C 1.70 registers the grid before deciding whether to send a batch.
 * 0x105afe6c normalizes two runs of lines, then 0x10636846 branches to
 * 0x1068f3fe to copy 32 bytes into layer 4. Keep the native scratch
 * buffer intact for the next output, including an attached HDMI display. */
struct grid_run {
    unsigned short x,y;
    u32 span;
    unsigned short step,lines;
};
struct grid_layer { struct grid_run horizontal,vertical; u32 paint[2]; };
_Static_assert(sizeof(struct grid_layer)==32,"C 1.70 grid layer");
static const struct z72_inline_site register_site={
    .site=0x10636846u,.original=0xbddaf058u,.continuation=0xbe03f058u,.island=0x100ffba8u
};
static enum z72_inline_result register_hook;
static u32 registered[2];

static u32 register_grid(u32 output,const struct grid_layer *stock)
{
    struct grid_layer layer;
    u32 style=Z72_LCD_GRID_FOLLOW;
    if ((output==Z72_LCD_OUTPUT || output==Z72_EVF_OUTPUT) &&
        Z72_DISPLAY_WORD(0xb25519b8u)==1 && output==z72_settled_output()) {
        int overlays=z72_lcd_preset_overlays();
        style=z72_lcd_grid_style(overlays);
        if (overlays!=Z72_LCD_NATIVE && style==Z72_LCD_GRID_FOLLOW) style=grid_style();
        u32 w=stock->horizontal.span,h=stock->vertical.span;
        if (style>GRID_FOUR && grid_is_lines(style) && w>=8 && h>=8 && w<=65535 && h<=65535) {
            layer=*stock;
            struct spacing x=spacing(w,style),y=spacing(h,style);
            layer.horizontal.y=layer.vertical.y+y.first;
            layer.horizontal.step=y.step;
            layer.horizontal.lines=y.lines;
            layer.vertical.x=layer.horizontal.x+x.first;
            layer.vertical.step=x.step;
            layer.vertical.lines=x.lines;
            stock=&layer;
        }
    }
    u32 result=CALL(0x1068f3ffu,u32,u32,const struct grid_layer *)(output,stock);
    if (output==Z72_LCD_OUTPUT || output==Z72_EVF_OUTPUT)
        __atomic_store_n(&registered[output==Z72_EVF_OUTPUT],style,__ATOMIC_RELEASE);
    return result;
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
    struct spacing horizontal=spacing(height,style),vertical=spacing(width,style);
    u32 first_x=vertical.first,first_y=horizontal.first;
    if(x+first_x+vertical_thickness>right || y+first_y+horizontal_thickness>bottom)
        return 0;
    v[0x16/2]=(unsigned short)(y+first_y);
    v[0x1a/2]=(unsigned short)(y+first_y+horizontal_thickness);
    v[0x20/2]=(unsigned short)(x+first_x);
    v[0x24/2]=(unsigned short)(x+first_x+vertical_thickness);
    v[0x10/2]=horizontal.step;
    v[0x1c/2]=vertical.step;
    p[0x12]=horizontal.lines;
    p[0x1e]=vertical.lines;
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
    int lcd_style=channel==Z72_DISPLAY_SECONDARY && command==0x42060004u
        ? z72_lcd_photo_grid_style() : Z72_LCD_NATIVE;
    if (lcd_style!=Z72_LCD_NATIVE && lcd_style!=Z72_LCD_GRID_FOLLOW) {
        style=(u32)lcd_style;
    } else if (lcd_style==Z72_LCD_NATIVE && channel==Z72_DISPLAY_SECONDARY &&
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
    if (register_hook==Z72_INLINE_BUSY && Z72_DISPLAY_WORD(0xb25519b8u)==1 &&
        z72_lcd_preset_overlays()!=Z72_LCD_NATIVE)
        register_hook=z72_inline_entry_install(&register_site,(u32)register_grid);
    output_before=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS);
    grid_guides_update();
    if (!z72_live_photo_ready()) return;
    for (u32 i=0;i<GRID_HOOK_COUNT;++i) {
        if (grid_hooks[i]!=Z72_INLINE_BUSY) continue;
        u32 target=(u32)(i<2 ? grid_property : viewport_grid_property);
        grid_hooks[i]=z72_inline_call_install(&grid_sites[i],target);
    }
    if (lcd_refresh_hook==Z72_INLINE_BUSY && grid_hooks[0]==Z72_INLINE_READY &&
        grid_hooks[2]==Z72_INLINE_READY && grid_hooks[3]==Z72_INLINE_READY)
        lcd_refresh_hook=z72_inline_call_install(&lcd_refresh_site,(u32)refresh_grid);
}

/* 0x10636668 reads the per-output widget flag. The renderer can reset
 * its flags on handoff or finish an older command after a preset change.
 * Repair either direction only once the renderer has settled. */
static int evf_grid_needs_sync(u32 style,u32 enabled,u32 visible)
{
    const u32 state=Z72_DISPLAY_WORD(0xb1808580u);
    if (state!=0xb1d178dcu || Z72_DISPLAY_BYTE(state+0x511)!=3) return 0;
    if (Z72_DISPLAY_BYTE(state+4)!=3) return 0;
    u32 requested=Z72_DISPLAY_BYTE(state+0x229),applied=Z72_DISPLAY_BYTE(state+0x228);
    /* Keep the last EVF snapshot across the menu transition for export. */
    __atomic_store_n(&evf_layer_state,1u|(style<<4)|(enabled<<8)|(visible<<9)|
                    (requested<<10)|(applied<<11),__ATOMIC_RELAXED);
    if (requested!=applied || requested==enabled || visible!=enabled) {
        evf_retry_after=0;
        return 0;
    }
    return !evf_retry_after || (int)(CALL(0x1062e59du,u32,void)()-evf_retry_after)>=0;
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
    int overlays=z72_lcd_preset_overlays();
    u32 style=z72_lcd_grid_style(overlays);
    int lcd_style=output==Z72_LCD_OUTPUT ? z72_lcd_photo_grid_style() : Z72_LCD_NATIVE;
    int lcd_owned=lcd_style!=Z72_LCD_NATIVE;
    if (lcd_owned) style=(u32)lcd_style;
    int follow=style==Z72_LCD_GRID_FOLLOW;
    int owned=lcd_owned || !follow;
    /* A menu or mode transition can rebuild the stock layer without
     * changing viewport dimensions or the saved DISP style. */
    int stale=register_hook==Z72_INLINE_READY && Z72_DISPLAY_WORD(0xb25519b8u)==1 &&
        overlays!=Z72_LCD_NATIVE &&
        __atomic_load_n(&registered[output==Z72_EVF_OUTPUT],__ATOMIC_ACQUIRE)!=(owned ? style : grid_style());
    int evf_preset=z72_live_photo_ready() && output==Z72_EVF_OUTPUT && overlays!=Z72_LCD_NATIVE;
    if (!owned && last->style==style && !evf_preset && !stale) return 0;
    u32 origin=Z72_DISPLAY_WORD(0xb23cd1d0u),size=Z72_DISPLAY_WORD(0xb23cd1d4u);
    u32 enabled=follow ? CALL(0x1063c7d5u,u32,u32)(0x112d)==1 : style!=GRID_OFF;
    if (lcd_owned && follow) style=grid_style();
    u32 visible=!!CALL(0x10636669u,u32,u32,u32)(output,4);
    int repair=evf_preset && evf_grid_needs_sync(style,enabled,visible);
    if (!owned && last->style==style && !repair && !stale) return 0;
    if (repair || enabled!=visible || (enabled && (stale || last->style!=style || last->origin!=origin || last->size!=size))) {
        if (CALL(0x10631947u,u32,void)()!=output || CALL(0x106316d5u,u32,void)()!=output ||
            z72_settled_output()!=output || z72_display_work_pending() ||
            !CALL(0x105afeebu,u32,void)() || CALL(0x106200e7u,u32,void)() ||
            CALL(0x1061dd6du,u32,u32)(0x2b) || CALL(0x1061dd6du,u32,u32)(0x89) ||
            (enabled && !CALL(0x105afe6du,u32,u32)(output==Z72_LCD_OUTPUT ? 0u : 2u)) ||
            ((repair || enabled!=visible) && !CALL(0x1063644bu,u32,u32,u32,u32)(output,4,enabled))) return owned;
        /* The visibility command is asynchronous. Allow it to reach the
         * renderer before retrying a stale per-output flag. */
        if (evf_preset && (repair || enabled!=visible))
            evf_retry_after=CALL(0x1062e59du,u32,void)()+100u;
        if (repair) __atomic_fetch_add(&evf_repairs,1,__ATOMIC_RELAXED);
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

static void collect_grid(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"visibility_hook",grid_hooks[0]==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"refresh_hook",grid_hooks[1]==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"viewport_hooks",(grid_hooks[2]==Z72_INLINE_READY)+(grid_hooks[3]==Z72_INLINE_READY));
    z72_diagnostics_u32(log,"evf_overrides",__atomic_load_n(&evf_overrides,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"evf_viewport_blocks",__atomic_load_n(&evf_viewport_blocks,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"evf_repairs",__atomic_load_n(&evf_repairs,__ATOMIC_RELAXED));
    u32 layer=__atomic_load_n(&evf_layer_state,__ATOMIC_RELAXED);
    if (!layer) return;
    z72_diagnostics_u32(log,"evf_style",(layer>>4)&7u);
    z72_diagnostics_u32(log,"evf_enabled",(layer>>8)&1u);
    z72_diagnostics_u32(log,"evf_visible",(layer>>9)&1u);
    z72_diagnostics_u32(log,"evf_requested",(layer>>10)&1u);
    z72_diagnostics_u32(log,"evf_applied",(layer>>11)&1u);
}

static const struct z72_diagnostics_source grid_diagnostics={
    .section="framing_grid",.collect=collect_grid,
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_framing_grid={
    .resources=&grid_resources,.prepare_hooks=grid_menu_prepare,.install_hooks=grid_menu_publish,
    .load_settings=restore,.before_display_packet=observe_packet,.update_live=before_live,.after_live=after_live,
    .draw_content=grid_guide_draw,.reset_custom=grid_guides_reset,.diagnostics=&grid_diagnostics
};
