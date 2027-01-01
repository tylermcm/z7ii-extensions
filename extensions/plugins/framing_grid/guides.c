/* SPDX-License-Identifier: MIT */
/* Composition guides for the framing grid (issue #7): golden spiral, golden
 * triangles and dynamic symmetry, drawn as one OpenVG stroked path into the
 * rear-monitor GUI layer of photo live view.
 *
 * Like the composition reference, the guide is an underlay: it is drawn right
 * after each Nikon clear (graphics command 0x17), scissored to the cleared
 * rectangle, and Nikon's widgets paint over it. Nikon clears before it
 * repaints, so nothing is erased by hand. A change of the wanted guide while
 * live view stays up (Custom DISP page with its own grid) asks Nikon for one
 * full clear and redraw. docs/composition-guides.md has the evidence.
 */
#include "guides.h"
#include "guide_assets.h"
#include "display_state.h"
#include "graphics.h"
#include "lcd_orientation.h"
#include "f2_menu.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    LCD_W=Z72_LCD_WIDTH, LCD_H=Z72_LCD_HEIGHT, LCD_TARGET=2, SCRATCH_TARGET=1, CLIP_RECTS=32,
    LCD_OSD=0xb181d384u, GRAPHICS_TASK_ID=0xb1808bd0u, CURRENT_CONTEXT=0x106449afu,
    REQUEST_CLEAR=0x105a9669u, REQUEST_REDRAW=0x10554cf9u, OPENVG_EXPORTS=0x1239ae28u
};
/* C 1.70 OpenVG entry points, checked against the firmware's export table. */
enum {
    VG_FINISH=0x106432cbu, VG_SETF=0x106433afu, VG_SETI=0x106433cbu, VG_SETFV=0x106433e7u,
    VG_SETIV=0x10643407u, VG_GETF=0x10643427u, VG_GETI=0x10643441u, VG_GET_VECTOR_SIZE=0x1064345bu,
    VG_GETFV=0x10643475u, VG_GETIV=0x10643495u, VG_SET_PARAMETERI=0x10643557u,
    VG_SET_PARAMETERFV=0x106435fbu, VG_CREATE_PATH=0x10643acfu, VG_DESTROY_PATH=0x10643b23u,
    VG_APPEND_PATH_DATA=0x10643b8du, VG_DRAW_PATH=0x10643cbbu, VG_CREATE_PAINT=0x10643cf9u,
    VG_DESTROY_PAINT=0x10643d13u, VG_SET_PAINT=0x10643d2bu, VG_GET_PAINT=0x10643d47u
};
enum {
    VG_MATRIX_MODE=0x1100, VG_BLEND_MODE=0x1104, VG_SCISSOR_RECTS=0x1106,
    VG_STROKE_LINE_WIDTH=0x1110, VG_STROKE_CAP_STYLE=0x1111, VG_STROKE_JOIN_STYLE=0x1112,
    VG_STROKE_DASH_PATTERN=0x1114, VG_SCISSORING=0x1131,
    VG_MATRIX_PATH_USER_TO_SURFACE=0x1400, VG_BLEND_SRC_OVER=0x2003, VG_CAP_BUTT=0x1700,
    VG_JOIN_ROUND=0x1801, VG_PAINT_TYPE=0x1a00, VG_PAINT_COLOR=0x1a01, VG_PAINT_TYPE_COLOR=0x1b00,
    VG_PATH_DATATYPE_S_32=2, VG_PATH_CAPABILITY_ALL=0xfff, VG_STROKE_PATH=1, MAX_DASHES=16,
    /* IEEE-754 bits: the module is soft-float. Coordinates are 1/16 pixel. */
    FLOAT_SIXTEENTH=0x3d800000u, FLOAT_TWO=0x40000000u, FLOAT_ONE=0x3f800000u,
    FLOAT_GRAY=0x3f58d8d9u /* 216/255, Nikon's light grid gray */
};
enum { MAX_SEGMENTS=48, MAX_POINTS=48, MAX_ANCHORS=8, SETTLE_PASSES=20 };

static const u32 full_rect[7]={0,0,LCD_W,LCD_H,0,0,0};
static u32 ready;                 /* Export table matched at prepare. */
static u32 wanted;                /* GUI task: style to show now, 0 for none. */
static u32 shown;                 /* Style last painted over the whole layer. */
static u32 kicked;                /* GUI task: a full repaint was requested. */
static u32 verified;              /* GUI task: anchors were seen painted. */
static u32 settle;                /* GUI task: passes since live view began. */
static int coordinates[2*MAX_POINTS];
static unsigned char commands[MAX_SEGMENTS];
static u32 built_style,built_segments,built_anchors[MAX_ANCHORS],built_anchor_count;
/* The GUI task keeps its own copy for the erased-layer check. */
static int gui_xy[2*MAX_POINTS];
static unsigned char gui_commands[MAX_SEGMENTS];
static u32 gui_style,anchor_count,anchors[MAX_ANCHORS];
volatile u32 grid_guide_draws,grid_guide_failures,grid_guide_kicks;



/* Firmware check: the names and addresses in the OpenVG export table. */
static int name_is(u32 address,const char *name)
{
    if (address<0x10020000u || address>0x12400000u) return 0;
    const volatile char *s=(const volatile char *)address;
    for (u32 i=0;;++i) {
        if (s[i]!=name[i]) return 0;
        if (!name[i]) return 1;
    }
}

int grid_guides_prepare(void)
{
    static const struct { unsigned char index; const char *name; u32 address; } used[]={
        {2,"vgFinish",VG_FINISH},{3,"vgSetf",VG_SETF},{4,"vgSeti",VG_SETI},{5,"vgSetfv",VG_SETFV},
        {6,"vgSetiv",VG_SETIV},{7,"vgGetf",VG_GETF},{8,"vgGeti",VG_GETI},
        {9,"vgGetVectorSize",VG_GET_VECTOR_SIZE},{10,"vgGetfv",VG_GETFV},{11,"vgGetiv",VG_GETIV},
        {13,"vgSetParameteri",VG_SET_PARAMETERI},{14,"vgSetParameterfv",VG_SET_PARAMETERFV},
        {36,"vgCreatePath",VG_CREATE_PATH},{38,"vgDestroyPath",VG_DESTROY_PATH},
        {42,"vgAppendPathData",VG_APPEND_PATH_DATA},{50,"vgDrawPath",VG_DRAW_PATH},
        {51,"vgCreatePaint",VG_CREATE_PAINT},{52,"vgDestroyPaint",VG_DESTROY_PAINT},
        {53,"vgSetPaint",VG_SET_PAINT},{54,"vgGetPaint",VG_GET_PAINT}
    };
    const volatile u32 *table=(const volatile u32 *)OPENVG_EXPORTS;
    u32 ok=1;
    for (u32 i=0;i<sizeof(used)/sizeof(*used);++i)
        ok&=name_is(table[2*used[i].index],used[i].name) && table[2*used[i].index+1]==used[i].address;
    __atomic_store_n(&ready,ok,__ATOMIC_RELEASE);
    return 1; /* Straight grids work without guides. */
}

int grid_guides_available(void) { return __atomic_load_n(&ready,__ATOMIC_ACQUIRE); }

/* Asset and mirror for a guide style. */
static const struct guide_asset *asset(u32 style,u32 *mirror)
{
    if (style>=GRID_DYNAMIC) { *mirror=0; return &guide_assets[GUIDE_ASSET_DYNAMIC]; }
    if (style>=GRID_TRIANGLES) { *mirror=style-GRID_TRIANGLES; return &guide_assets[GUIDE_ASSET_TRIANGLES]; }
    *mirror=style-GRID_SPIRAL;
    return &guide_assets[GUIDE_ASSET_SPIRAL];
}

static u32 map(u32 v,u32 flip,u32 size) { return ((flip ? GUIDE_UNIT-v : v)*size)>>15; }

/* Path data in 1/16 pixel and anchor pixel indices for one guide style.
 * Bit 0 of the mirror mirrors left-right, bit 1 top-bottom. */
u32 grid_guide_build(u32 style,int *xy,unsigned char *cmd,u32 *anchor_out,u32 *anchor_total)
{
    if (!grid_is_guide(style)) return 0;
    u32 mirror;
    const struct guide_asset *a=asset(style,&mirror);
    if (a->segments>MAX_SEGMENTS || a->points>MAX_POINTS || a->anchors>MAX_ANCHORS) return 0;
    for (u32 i=0;i<a->segments;++i) cmd[i]=a->commands[i];
    for (u32 i=0;i<a->points;++i) {
        xy[2*i]=(int)map(a->xy[2*i],mirror&1u,LCD_W*16);
        xy[2*i+1]=(int)map(a->xy[2*i+1],mirror&2u,LCD_H*16);
    }
    for (u32 i=0;i<a->anchors;++i) {
        u32 x=map(a->anchor_xy[2*i],mirror&1u,LCD_W),y=map(a->anchor_xy[2*i+1],mirror&2u,LCD_H);
        if (x>=LCD_W) x=LCD_W-1;
        if (y>=LCD_H) y=LCD_H-1;
        anchor_out[i]=y*LCD_W+x;
    }
    *anchor_total=a->anchors;
    return a->segments;
}

static u32 geti(u32 t) { return CALL(VG_GETI,u32,u32)(t); }
static void seti(u32 t,u32 v) { CALL(VG_SETI,void,u32,u32)(t,v); }

/* Path and paint live in Nikon's OpenVG context and are made once per
 * guide; a new context (handles not ours any more) is simply forgotten. */
static u32 cache_context,cache_path,cache_paint,cache_style;

static int prepare_handles(u32 style,u32 context)
{
    if (context!=cache_context) {
        cache_path=cache_paint=cache_style=0;
        cache_context=context;
    }
    if (cache_path && cache_style!=style) {
        CALL(VG_DESTROY_PATH,void,u32)(cache_path);
        cache_path=cache_style=0;
    }
    if (!cache_paint) {
        static const u32 color[4]={FLOAT_GRAY,FLOAT_GRAY,FLOAT_GRAY,FLOAT_ONE};
        cache_paint=CALL(VG_CREATE_PAINT,u32,void)();
        if (!cache_paint) return 0;
        CALL(VG_SET_PARAMETERI,void,u32,u32,u32)(cache_paint,VG_PAINT_TYPE,VG_PAINT_TYPE_COLOR);
        CALL(VG_SET_PARAMETERFV,void,u32,u32,u32,const u32 *)(cache_paint,VG_PAINT_COLOR,4,color);
    }
    if (!cache_path) {
        cache_path=CALL(VG_CREATE_PATH,u32,u32,u32,u32,u32,u32,u32,u32)(
            0,VG_PATH_DATATYPE_S_32,FLOAT_SIXTEENTH,0,built_segments,2*MAX_POINTS,VG_PATH_CAPABILITY_ALL);
        if (!cache_path) return 0;
        CALL(VG_APPEND_PATH_DATA,void,u32,u32,const unsigned char *,const int *)(
            cache_path,built_segments,commands,coordinates);
        cache_style=style;
    }
    return 1;
}

/* One stroke of the guide with the current scissor. Everything changed is
 * put back, so Nikon's next primitive sees its own state. */
static int stroke(u32 style)
{
    if (style!=built_style) {
        built_segments=grid_guide_build(style,coordinates,commands,built_anchors,&built_anchor_count);
        built_style=built_segments ? style : 0;
    }
    u32 context=CALL(CURRENT_CONTEXT,u32,void)();
    if (!built_segments || !context) return 0;
    u32 dashes=CALL(VG_GET_VECTOR_SIZE,u32,u32)(VG_STROKE_DASH_PATTERN);
    if (dashes>MAX_DASHES || !prepare_handles(style,context)) {
        ++grid_guide_failures;
        return 0;
    }
    u32 dash[MAX_DASHES];
    if (dashes) CALL(VG_GETFV,void,u32,u32,u32 *)(VG_STROKE_DASH_PATTERN,dashes,dash);
    u32 mode=geti(VG_MATRIX_MODE),blend=geti(VG_BLEND_MODE),cap=geti(VG_STROKE_CAP_STYLE);
    u32 join=geti(VG_STROKE_JOIN_STYLE),width=CALL(VG_GETF,u32,u32)(VG_STROKE_LINE_WIDTH);
    u32 previous=CALL(VG_GET_PAINT,u32,u32)(VG_STROKE_PATH);
    /* Nikon's own primitives draw in the current path matrix without loading
     * one, so the guide uses the same 720 x 480 coordinates as its clears. */
    seti(VG_MATRIX_MODE,VG_MATRIX_PATH_USER_TO_SURFACE);
    seti(VG_BLEND_MODE,VG_BLEND_SRC_OVER);
    seti(VG_STROKE_CAP_STYLE,VG_CAP_BUTT);
    seti(VG_STROKE_JOIN_STYLE,VG_JOIN_ROUND);
    CALL(VG_SETF,void,u32,u32)(VG_STROKE_LINE_WIDTH,FLOAT_TWO);
    if (dashes) CALL(VG_SETFV,void,u32,u32,const u32 *)(VG_STROKE_DASH_PATTERN,0,0);
    CALL(VG_SET_PAINT,void,u32,u32)(cache_paint,VG_STROKE_PATH);
    CALL(VG_DRAW_PATH,void,u32,u32)(cache_path,VG_STROKE_PATH);
    CALL(VG_SET_PAINT,void,u32,u32)(previous,VG_STROKE_PATH);
    CALL(VG_SETF,void,u32,u32)(VG_STROKE_LINE_WIDTH,width);
    if (dashes) CALL(VG_SETFV,void,u32,u32,const u32 *)(VG_STROKE_DASH_PATTERN,dashes,dash);
    seti(VG_STROKE_JOIN_STYLE,join);
    seti(VG_STROKE_CAP_STYLE,cap);
    seti(VG_BLEND_MODE,blend);
    seti(VG_MATRIX_MODE,mode);
    ++grid_guide_draws;
    return 1;
}

/* Emulator-only probe build (-DZ72_GUIDE_PROBE=style): the emulator has no
 * shooting screen, so the probe paints that guide under the menu's clears to
 * exercise the OpenVG path on the real C 1.70 renderer. Never shipped. */
static int live(void)
{
#ifdef Z72_GUIDE_PROBE
    return (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==Z72_LCD_OUTPUT;
#endif
    return (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==Z72_LCD_OUTPUT && z72_f2_photo_context();
}

static int full(const u32 *rect)
{
    return !rect[0] && !rect[1] && rect[2]==LCD_W && rect[3]==LCD_H;
}

/* Composition reference hook: it owns the clear and has drawn its texture
 * with the scissor still set; the guide goes on top of the reference. */
void z72_guide_underlay(int whole_layer)
{
    u32 style=__atomic_load_n(&wanted,__ATOMIC_ACQUIRE);
    if (!grid_is_guide(style) || !live()) return;
    if (stroke(style) && whole_layer) __atomic_store_n(&shown,style,__ATOMIC_RELEASE);
}

static int clamp(int value,int low,int high)
{
    return value<low ? low : value>high ? high : value;
}

/* Same sequence as the composition reference: Nikon's clear, then the guide
 * scissored to the cleared rectangle (and Nikon's own scissor, if on). */
static u32 clear_and_stroke(volatile u32 *message,const u32 *rect,u32 style,u32 layer)
{
    u32 graphics=CALL(CURRENT_CONTEXT,u32,void)();
    if (!graphics) return 0;
    u32 enabled=geti(VG_SCISSORING);
    u32 old_count=WORD(WORD(graphics+0x1c)+0x208),count=0;
    if (old_count>CLIP_RECTS) return 0;
    int old[CLIP_RECTS][4],clipped[CLIP_RECTS][4];
    if (old_count) CALL(VG_GETIV,void,u32,u32,void *)(VG_SCISSOR_RECTS,old_count*4,old);
    if (!enabled) {
        for (u32 i=0;i<4;++i) clipped[0][i]=(int)rect[i];
        count=1;
    } else {
        int x0=(int)rect[0],y0=(int)rect[1],x1=x0+(int)rect[2],y1=y0+(int)rect[3];
        for (u32 i=0;i<old_count;++i) {
            int left=clamp(old[i][0],x0,x1),bottom=clamp(old[i][1],y0,y1);
            int right=clamp((int)((u32)old[i][0]+(u32)old[i][2]),x0,x1);
            int top=clamp((int)((u32)old[i][1]+(u32)old[i][3]),y0,y1);
            if (right<=left || top<=bottom) continue;
            clipped[count][0]=left; clipped[count][1]=bottom;
            clipped[count][2]=right-left; clipped[count++][3]=top-bottom;
        }
    }
    u32 local[7]={message[0],message[1],message[2],(u32)z72_graphics_defer_completion,message[4],message[5],0};
    /* The dark frame of Viewfinder area comes later in the list and needs every
     * clear. It goes below the guide. */
    z72_graphics_draw_content_after(grid_guide_draw,local);
    if (count) {
        CALL(VG_SETIV,void,u32,u32,const void *)(VG_SCISSOR_RECTS,count*4,clipped);
        if (!enabled) seti(VG_SCISSORING,1);
        if (stroke(style) && layer && full(rect)) __atomic_store_n(&shown,style,__ATOMIC_RELEASE);
        CALL(VG_FINISH,void,void)();
        CALL(VG_SETIV,void,u32,u32,const void *)(VG_SCISSOR_RECTS,old_count*4,old);
        if (!enabled) seti(VG_SCISSORING,0);
    }
    message[6]=local[6];
    CALL(message[3],void,u32,u32)(0x42010062u,local[6]);
    return 1;
}

/* Graphics task, draw_content: Nikon's clear on the rear-monitor GUI layer
 * (target 2) or on its temporary present surface (target 1, full clears). */
u32 grid_guide_draw(volatile u32 *message)
{
#ifdef Z72_GUIDE_PROBE
    static volatile u32 probe_seen[4] __attribute__((used));
    if (message[4]==Z72_GRAPHICS_FAMILY+0x11) ++probe_seen[0];
    if (message[4]==Z72_GRAPHICS_FAMILY+0x17) ++probe_seen[1];
    ++probe_seen[3];
    /* Menus paint an opaque background over any underlay, so the probe also
     * strokes on top, unscissored, before each queued finish (0x11). */
    if (message[4]==Z72_GRAPHICS_FAMILY+0x11 && (BYTE(Z72_GRAPHICS_TARGET)==LCD_TARGET || BYTE(Z72_GRAPHICS_TARGET)==SCRATCH_TARGET) &&
        CALL(CURRENT_CONTEXT,u32,void)()) {
        u32 enabled=geti(VG_SCISSORING);
        if (enabled) seti(VG_SCISSORING,0);
        CALL(0x10643295u,u32,void)();
        stroke(Z72_GUIDE_PROBE);
        probe_seen[2]=CALL(0x10643295u,u32,void)()|(BYTE(Z72_GRAPHICS_TARGET)<<16); /* vgGetError */
        if (enabled) seti(VG_SCISSORING,1);
        return 0;
    }
#endif
    if (message[4]!=Z72_GRAPHICS_FAMILY+0x17) return 0;
#ifdef Z72_GUIDE_PROBE
    u32 style=Z72_GUIDE_PROBE;
#else
    u32 style=__atomic_load_n(&wanted,__ATOMIC_ACQUIRE);
#endif
    if (!grid_is_guide(style) || composition_owns_clear()) return 0;
    u32 address=message[5],completion=message[3],target=BYTE(Z72_GRAPHICS_TARGET);
    if ((target!=LCD_TARGET && target!=SCRATCH_TARGET) ||
        (completion!=Z72_GRAPHICS_COMPLETE && completion!=(u32)z72_graphics_defer_completion) ||
        address<0xb1800000u || address>0xc0000000u-7u*4 || (address&3u)) return 0;
    const volatile u32 *source=(const volatile u32 *)address;
    u32 rect[4]={source[0],source[1],source[2],source[3]};
    if (source[4] || source[5] || source[6] || !rect[2] || !rect[3] || rect[0]>=LCD_W ||
        rect[1]>=LCD_H || rect[2]>LCD_W-rect[0] || rect[3]>LCD_H-rect[1] || !live()) return 0;
    if (target==SCRATCH_TARGET && !full(rect)) return 0;
    return clear_and_stroke(message,rect,style,target==LCD_TARGET);
}

static int active_osd(u32 canvas)
{
    u32 index;
    return canvas && CALL(0x1056a091u,u32,u32,u32,u32,u32 *)(canvas,LCD_W|(LCD_H<<16),0,&index) &&
        index && index==CALL(0x1056a0dbu,u32,void)();
}

/* 1 if every anchor of the shown guide is transparent, 0 if any is not,
 * -1 if the layer cannot be read. The dark frame of Viewfinder area alone does
 * not count: it is back right after Nikon blanks the layer, without the guide. */
static int anchors_erased(void)
{
    u32 canvas=WORD(LCD_OSD);
    if ((canvas&3u) || canvas<0xbd200000u || canvas>0xd0000000u-LCD_W*LCD_H*4 ||
        !anchor_count || !active_osd(canvas)) return -1;
    const volatile u32 *pixels=(const volatile u32 *)canvas;
    for (u32 i=0;i<anchor_count;++i) {
        const u32 pixel=pixels[anchors[i]];
        if ((pixel>>24) && pixel!=Z72_XPAN_SHADE) return 0;
    }
    return 1;
}

static int lcd_ready(void)
{
    if (!HALF(GRAPHICS_TASK_ID) || !WORD(LCD_OSD)) return 0;
    const unsigned short *size=CALL(0x10635147u,const unsigned short *,u32)(0);
    return size && size[0]==LCD_W && size[1]==LCD_H && !z72_display_work_pending();
}

static void kick(void)
{
    kicked=1; verified=0; ++grid_guide_kicks;
    if (BYTE(Z72_GRAPHICS_TARGET)==LCD_TARGET) CALL(REQUEST_CLEAR,void,const u32 *)(full_rect);
    CALL(REQUEST_REDRAW,void,void)();
}

/* A Custom DISP page with its own grid shows no guide, also while a capture
 * hides the page from the overlay policy. */
static int page_follows(void)
{
    const int page=z72_lcd_photo_grid_style();
    return (page==Z72_LCD_NATIVE || page==Z72_LCD_GRID_FOLLOW) &&
           z72_lcd_grid_style(z72_lcd_preset_overlays())==Z72_LCD_GRID_FOLLOW;
}

/* GUI task, before Nikon's live pass. */
void grid_guides_update(void)
{
    u32 style=grid_style(),next=0;
    if (grid_guides_available() && grid_is_guide(style) && live() && page_follows()) next=style;
    __atomic_store_n(&wanted,next,__ATOMIC_RELEASE);
    if (!live()) {
        /* Menus, playback and the EVF repaint the whole layer themselves. */
        __atomic_store_n(&shown,0,__ATOMIC_RELEASE);
        kicked=verified=settle=0;
        return;
    }
    if (settle<SETTLE_PASSES) ++settle;
    if (next!=gui_style) {
        gui_style=grid_guide_build(next,gui_xy,gui_commands,anchors,&anchor_count) ? next : 0;
        if (!gui_style) anchor_count=0;
    }
    u32 painted=__atomic_load_n(&shown,__ATOMIC_ACQUIRE);
    if (painted==next && next) kicked=0;
    if (!lcd_ready()) return;
    if (painted!=next) {
        /* Erase a guide no longer wanted, or paint a new one everywhere. One
         * request per change; Nikon's next full clear settles it. */
        /* Entering live view, Nikon's own full repaint usually paints it. */
        if (!kicked && (!next || settle>=SETTLE_PASSES)) {
            if (!next) __atomic_store_n(&shown,0,__ATOMIC_RELEASE);
            kick();
        }
        return;
    }
    if (!next || gui_style!=next) return;
    /* Nikon sometimes blanks the layer without a clear (after a capture).
     * Only once the guide was seen in place may an erased layer ask for a
     * repaint, so a layer this code cannot read never loops. */
    int erased=anchors_erased();
    if (!erased) verified=1;
    else if (erased>0 && verified && !kicked) kick();
}

/* Reset custom settings: a guide goes back to Off; line grids are left as Nikon resets them.
 * Phases follow features.h: snapshot, apply, restore on a later failure, commit. */
int grid_guides_reset(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=grid_style(); return 1; }
    if (phase==Z72_RESET_RESTORE) return grid_style()==state[0] || grid_save(state[0]);
    return !grid_is_guide(grid_style()) || grid_save(GRID_OFF);
}
