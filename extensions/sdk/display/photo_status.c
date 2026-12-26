/* SPDX-License-Identifier: MIT */
#include "photo_status.h"
#include "features.h"
#include "inline_call.h"
#include "photo_capture_state.h"

#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    LIVE_POOL=0xb202ce20u, LCD_ROOT=0xb202ce28u, EVF_ROOT=0xb202cfb8u,
    STATUS_SLOT=1189, STATUS_WIDGET_ID=0x2f24, /* 1189–1197, before calibration and battery. */
    EVF_X=1084, EVF_Y=228, SPRITE_PAINTER=0x10650bd1u,
    /* The black bar above the viewfinder picture ends at y 54. By photos and the drawing in Nikon's
     * manual, the battery takes x 81-140 in it, and the power plug or the slot of a battery grip
     * follows up to about 158. Vibration reduction starts at 246, then come the focal length, flash
     * and release mode. Only the live view preview indicator (177-227) needs the space between them.
     * While it is shown, our icon goes left of the battery. */
    EVF_LEFT_X=160, EVF_LEFT_Y=10, EVF_ASIDE_X=8, PREVIEW_WIDGET=56,
    LEFT_PLACE=Z72_PHOTO_STATUS_COUNT-1 /* The last place of a row moves to the left while an icon needs it. */
};
enum { STATUS_LCD, STATUS_LCD_FALLBACK, STATUS_EVF, STATUS_LAYOUTS };
static const struct { z72_u32 root,x,y,left_x,left_y,left_width; } layouts[STATUS_LAYOUTS]={
    {LCD_ROOT,Z72_PHOTO_STATUS_LCD_X,Z72_PHOTO_STATUS_LCD_Y,Z72_PHOTO_STATUS_LEFT_X,Z72_PHOTO_STATUS_LEFT_Y,Z72_PHOTO_STATUS_SIZE},
    {LCD_ROOT,Z72_PHOTO_STATUS_LCD_FALLBACK_X,Z72_PHOTO_STATUS_LCD_Y,0,0,0}, /* The row above keeps the left icon. */
    {EVF_ROOT,EVF_X,EVF_Y,EVF_LEFT_X,EVF_LEFT_Y,Z72_PHOTO_STATUS_BAR_WIDTH}
};

/* The native live GUI owns and frees these objects. Revalidate each slot
 * against the current pool before using an object across GUI rebuilds. */
static z72_u32 status_objects[STATUS_LAYOUTS][Z72_PHOTO_STATUS_COUNT];
static z72_u32 last_output,last_orientation,last_movie_layout;
/* The native draw can clear widget dirtiness before an interrupted submit. */
static z72_u32 retry_slots;
static enum z72_inline_result status_draw_hook;
static const struct z72_inline_site status_draw_site={
    .site=0x10637c60u,.original=0xfdaff64cu,.continuation=0x21004a12u,.island=0x100ffeb0u
};
static z72_u32 last_page,repaint_passes;
static int indicator_cut; /* Kept until a stock redraw, because drawing can be interrupted. */
static volatile z72_u32 invalidated;
enum { REPAINT_PASSES=8u };

/* A DISP page change rebuilds the stock layer over the status row without
 * touching our objects, so they stay valid but unpainted. Repaint for a few
 * GUI passes after the page or a custom DISP preset changes. */
void z72_photo_status_invalidate(void) { invalidated=1; }

static z72_u32 live_status_output(void)
{
    z72_u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),op=BYTE(0xb202be70u);
    if (z72_photo_powering_off() || BYTE(0xb1821b18u) || WORD(0xb202f728u)!=0xb1821b1cu ||
        WORD(0xb181dabcu) || (menu>=1 && menu<=3) || (playback>=1 && playback<=3) ||
        (op!=0 && op!=2 && op!=5)) return 0;
    return z72_active_live_output();
}

static int ram_range(z72_u32 address,z72_u32 bytes)
{
    return !(address&3u) && address>=0xb1800000u && address<=0xb5f00000u-bytes;
}

static z72_u32 status_slots(z72_u32 pool)
{
    const z72_u32 end=STATUS_SLOT+STATUS_LAYOUTS*Z72_PHOTO_STATUS_COUNT;
    if (!ram_range(pool,12) || HALF(pool+4)<end) return 0;
    z72_u32 slots=WORD(pool+8);
    return ram_range(slots,4*end) ? slots : 0;
}

static int owns_sprite(z72_u32 layout,z72_u32 index,z72_u32 object)
{
    return object==status_objects[layout][index] && ram_range(object,0x140) &&
        WORD(object)==STATUS_WIDGET_ID+layout*Z72_PHOTO_STATUS_COUNT+index &&
        WORD(object+0x48)==layouts[layout].root && WORD(object+0x4c)==SPRITE_PAINTER;
}

static int status_mode_visible(z72_u32 mode)
{
    z72_u32 state=HALF(0xb202c016u);
    /* Movie live view uses display states 0 through 3, including recording. */
    return mode==1u ? !(state&0xffu) && (state>>8)<4u : !mode && !state;
}

static z72_u32 draw_live_status(z72_u32 root,z72_u32 abort_draw)
{
    z72_u32 mode=WORD(0xb25519b8u);
    if (status_mode_visible(mode) && !!last_movie_layout==(mode==1u) &&
        ((root==LCD_ROOT && last_output==Z72_LCD_OUTPUT) ||
         (root==EVF_ROOT && last_output==Z72_EVF_OUTPUT)) && live_status_output()==last_output) {
        z72_u32 slots=status_slots(WORD(LIVE_POOL));
        if (slots) {
            /* AF and capture updates can clear parts of the canvas without invalidating
             * our sprites. Include visible status icons in the stock draw batch.
             * The status sprites are appended to the native widget list. */
            for (z72_u32 layout=0;layout<STATUS_LAYOUTS;++layout) {
                if (layouts[layout].root!=root) continue;
                for (z72_u32 i=0;i<Z72_PHOTO_STATUS_COUNT;++i) {
                    z72_u32 object=WORD(slots+4*(STATUS_SLOT+layout*Z72_PHOTO_STATUS_COUNT+i));
                    if (owns_sprite(layout,i,object) && WORD(object+0x28)) WORD(object+0x44)=1;
                }
            }
        }
    }
    return CALL(0x104847c3u,z72_u32,z72_u32,z72_u32)(root,abort_draw);
}

static int control_visible(z72_u32 control,z72_u32 root)
{
    if (!BYTE(control+1)) return 0;
    z72_u32 object=WORD(control+0x24);
    return ram_range(object,0x4c) && WORD(object+0x48)==root && WORD(object+0x28);
}

static int stock_status_visible(void)
{
    /* These are the only C 1.70 LCD controls that can occupy the row under i.
     * A descriptor may allocate several objects for alternate stock states. */
    static const struct { z72_u32 controls,count; } rows[]={
        {0xb181e59cu,5}, {0xb181f8dcu,2}, {0xb1820894u,3}
    };
    for (z72_u32 i=0;i<sizeof(rows)/sizeof(rows[0]);++i)
        for (z72_u32 j=0;j<rows[i].count;++j)
            if (control_visible(rows[i].controls+48*j,LCD_ROOT)) return 1;
    return 0;
}

/* Shown for custom setting d9 while live view does not preview the exposure. */
static int preview_indicator_visible(void)
{
    const z72_u32 descriptor=WORD(0x1094aa24u+4*PREVIEW_WIDGET);
    if (!ram_range(descriptor,0x30)) return 0;
    const z72_u32 controls=WORD(descriptor+0x2c),count=BYTE(descriptor+0x28);
    if (!ram_range(controls,48*count)) return 0;
    for (z72_u32 i=0;i<count;++i)
        if (control_visible(controls+48*i,EVF_ROOT)) return 1;
    return 0;
}

/* The box must have the size of the bitmap. */
static void place_sprite(z72_u32 object,z72_u32 top_left,z72_u32 width)
{
    WORD(object+0x98)=WORD(object+0x10)=top_left;
    WORD(object+0x9c)=WORD(object+0x14)=top_left+(width|(Z72_PHOTO_STATUS_SIZE<<16));
}

static z72_u32 create_sprite(z72_u32 pool,z72_u32 root,z72_u32 slot,z72_u32 icon,z72_u32 top_left,z72_u32 width)
{
    z72_u32 object=CALL(0x10634623u,z72_u32,z72_u32,z72_u32,z72_u32)(pool,0,slot);
    if (!object) return 0;
    WORD(object)=STATUS_WIDGET_ID+slot-STATUS_SLOT;
    HALF(object+4)=2;
    WORD(object+8)=icon;
    WORD(object+0xc)=0; /* Native atlas bitmap. */
    place_sprite(object,top_left,width);
    WORD(object+0x34)=WORD(object+0x3c)=2; /* Direct RGBA foreground and backdrop. */
    WORD(object+0x38)=0xffffffffu;
    WORD(object+0x40)=0; /* Clear the old bitmap before drawing its RGBA asset. */
    WORD(object+0x48)=root;
    CALL(0x1065101bu,void,z72_u32)(object);
    CALL(0x10635cebu,void,z72_u32,z72_u32)(root,object);
    return object;
}

static z72_u32 update_row(z72_u32 layout,z72_u32 pool,z72_u32 slots,const z72_u32 *icons,z72_u32 left,int repaint)
{
    const int aside=left && layout==STATUS_EVF && preview_indicator_visible();
    const z72_u32 left_x=aside ? (z72_u32)EVF_ASIDE_X : layouts[layout].left_x;
    z72_u32 root=layouts[layout].root,dirty=0;
    for (z72_u32 i=0;i<Z72_PHOTO_STATUS_COUNT;++i) {
        z72_u32 slot=STATUS_SLOT+layout*Z72_PHOTO_STATUS_COUNT+i;
        z72_u32 bit=1u<<(slot-STATUS_SLOT);
        const int at_left=left && i==LEFT_PLACE;
        z72_u32 object=WORD(slots+4*slot),icon=at_left ? left : icons ? icons[i] : 0;
        const z72_u32 width=at_left ? layouts[layout].left_width : (z72_u32)Z72_PHOTO_STATUS_SIZE;
        const z72_u32 top_left=at_left ? left_x|(layouts[layout].left_y<<16) :
            (layouts[layout].x+(Z72_PHOTO_STATUS_COUNT-1-i)*Z72_PHOTO_STATUS_STEP)|(layouts[layout].y<<16);
        if (object && !owns_sprite(layout,i,object)) {
            retry_slots&=~bit;
            continue;
        }
        if (!object && icon) status_objects[layout][i]=object=create_sprite(pool,root,slot,icon,top_left,width);
        if (!object) {
            retry_slots&=~bit;
            continue;
        }
        if (icon && WORD(object+0x98)!=top_left) {
            /* Give the native painter one pass to clear the old place. */
            if (WORD(object+0x28) || WORD(object+0x44)) icon=0;
            else place_sprite(object,top_left,width);
        }
        if (icon && WORD(object+8)!=icon)
            CALL(0x106361c9u,void,z72_u32,z72_u32,z72_u32)(object,icon,0);
        if (!!WORD(object+0x28)!=!!icon) CALL(0x106361b7u,void,z72_u32,z72_u32)(object,icon!=0);
        if ((icon && repaint) || (retry_slots&bit)) {
            WORD(object+0x44)=1;
            WORD(root+0x44)=1;
        }
        if (WORD(object+0x44)) dirty|=bit;
    }
    return dirty;
}

/* Changes to the row above i that can uncover a stock control. */
static z72_u32 uncovered(z72_u32 slots,z72_u32 dirty)
{
    const z72_u32 bit=1u<<(STATUS_LCD*Z72_PHOTO_STATUS_COUNT+LEFT_PLACE);
    const z72_u32 object=WORD(slots+4*(STATUS_SLOT+STATUS_LCD*Z72_PHOTO_STATUS_COUNT+LEFT_PLACE));
    return (dirty&bit) && (WORD(object+0x98)&0xffffu)==Z72_PHOTO_STATUS_LEFT_X ? dirty&~bit : dirty;
}

/* The preview indicator can appear while our icon is still in its place. Clearing the icon then cuts the indicator. */
static int covers_preview_indicator(z72_u32 slots)
{
    const z72_u32 slot=STATUS_EVF*Z72_PHOTO_STATUS_COUNT+LEFT_PLACE,object=WORD(slots+4*(STATUS_SLOT+slot));
    return owns_sprite(STATUS_EVF,LEFT_PLACE,object) && (WORD(object+0x98)&0xffffu)==EVF_LEFT_X &&
        (WORD(object+0x28) || (retry_slots>>slot)&1u) && preview_indicator_visible();
}

void z72_live_status_update(z72_u32 output_before)
{
    z72_u32 output=live_status_output();
    if (!output || output_before!=output || (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=output) {
        last_output=0;
        return;
    }
    z72_u32 icons[Z72_PHOTO_STATUS_COUNT]={0};
    z72_u32 count=0,left=0;
    const z72_u32 mode=WORD(0xb25519b8u);
    const z72_u32 movie_layout=mode==1u ? 1u+BYTE(0xb202c017u) : 0;
    if (status_mode_visible(mode)) {
        for (z72_u32 i=0;i<Z72_FEATURE_COUNT && !movie_layout && !left;++i) {
            const struct z72_feature *feature=z72_feature_registry[i];
            if (feature->photo_status_left_icon) left=feature->photo_status_left_icon(output);
        }
        for (z72_u32 i=0;i<Z72_FEATURE_COUNT && count<Z72_PHOTO_STATUS_COUNT-!!left;++i) {
            const struct z72_feature *feature=z72_feature_registry[i];
            z72_u32 (*status_icon)(void)=movie_layout ? feature->movie_status_icon : feature->photo_status_icon;
            if (!status_icon) continue;
            z72_u32 icon=status_icon();
            if (icon) icons[count++]=icon;
        }
    }

    z72_u32 pool=WORD(LIVE_POOL);
    z72_u32 slots=status_slots(pool);
    if (!slots) return;
    int evf=output==Z72_EVF_OUTPUT;
    z72_u32 orientation=evf ? 0 : z72_lcd_live_orientation();
    if (z72_display_work_pending() || !CALL(0x1052336bu,z72_u32,void)()) return;
    if ((count || left) && status_draw_hook==Z72_INLINE_BUSY)
        status_draw_hook=z72_inline_call_install(&status_draw_site,(z72_u32)draw_live_status);
    z72_u32 page=CALL(0x1063c7d5u,z72_u32,z72_u32)(evf ? Z72_PHOTO_EVF_PAGE : Z72_PHOTO_LCD_PAGE);
    if (page!=last_page || __atomic_exchange_n(&invalidated,0,__ATOMIC_ACQ_REL)) repaint_passes=REPAINT_PASSES;
    last_page=page;
    int repaint=last_output!=output || last_orientation!=orientation || last_movie_layout!=movie_layout || repaint_passes;
    if (repaint_passes) --repaint_passes;
    z72_u32 dirty,restore_stock=0;
    if (evf) {
        indicator_cut|=covers_preview_indicator(slots);
        dirty=update_row(STATUS_EVF,pool,slots,icons,left,repaint);
        restore_stock=indicator_cut && (dirty>>(STATUS_EVF*Z72_PHOTO_STATUS_COUNT+LEFT_PLACE))&1u;
    } else {
        int landscape=orientation==Z72_LCD_LANDSCAPE || orientation==Z72_LCD_INVERTED;
        if (landscape && stock_status_visible()) {
            dirty=update_row(STATUS_LCD,pool,slots,0,left,repaint);
            restore_stock=uncovered(slots,dirty);
            dirty|=update_row(STATUS_LCD_FALLBACK,pool,slots,icons,0,repaint);
        } else {
            dirty=update_row(STATUS_LCD_FALLBACK,pool,slots,0,0,0);
            dirty|=update_row(STATUS_LCD,pool,slots,icons,left,repaint);
        }
    }
    last_output=output;
    last_orientation=orientation;
    last_movie_layout=movie_layout;
    retry_slots|=dirty;
    if (dirty && !z72_display_work_pending() && CALL(0x1052273fu,z72_u32,void)() &&
        !z72_display_work_pending() && live_status_output()==output &&
        (!movie_layout || CALL(0x10528e91u,z72_u32,void)())) {
        CALL(0x105218bbu,void,void)();
        retry_slots&=~dirty;
        if (restore_stock) {
            indicator_cut=0;
            CALL(0x10554cf9u,void,void)();
        }
    }
}
