/* SPDX-License-Identifier: MIT */
#include "photo_status.h"
#include "features.h"
#include "photo_capture_state.h"

#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    LIVE_POOL=0xb202ce20u, LCD_ROOT=0xb202ce28u, EVF_ROOT=0xb202cfb8u,
    STATUS_SLOT=1189, STATUS_WIDGET_ID=0x2f24, /* 1189–1197, before calibration and battery. */
    EVF_X=1084, EVF_Y=228, SPRITE_PAINTER=0x10650bd1u
};
enum { STATUS_LCD, STATUS_LCD_FALLBACK, STATUS_EVF, STATUS_LAYOUTS };
static const struct { z72_u32 root,x,y; } layouts[STATUS_LAYOUTS]={
    {LCD_ROOT,Z72_PHOTO_STATUS_LCD_X,Z72_PHOTO_STATUS_LCD_Y},
    {LCD_ROOT,Z72_PHOTO_STATUS_LCD_FALLBACK_X,Z72_PHOTO_STATUS_LCD_Y},
    {EVF_ROOT,EVF_X,EVF_Y}
};

/* The native live GUI owns and frees these objects. Revalidate each slot
 * against the current pool before using an object across GUI rebuilds. */
static z72_u32 objects[STATUS_LAYOUTS][Z72_PHOTO_STATUS_COUNT];
static z72_u32 last_output,last_orientation,last_page,repaint_passes,last_focus;
static volatile z72_u32 invalidated,focus_held;
enum {
    PHOTO_LCD_PAGE=0x3b15u, REPAINT_PASSES=8u, SHUTTER_HALF=0xb18698e4u, AF_ON=0xb18698f4u,
    LIVE_OSD=0xb181d384u, SAMPLE_GRID=6, SAMPLES=SAMPLE_GRID*SAMPLE_GRID,
    SETTLE_PASSES=2, RELEARN_MISSES=3
};

/* Repaint only when the icon was overwritten: after a paint settles, keep the
 * OSD pixels on a 6 x 6 grid of the icon, and repaint when they change (a
 * Nikon layer drawn or cleared over it, AF-area display for one). Learn only
 * with AF idle, so a layer present only during AF is never taken as ours. */
struct status_check {
    z72_u32 icon,settle,learned,misses;
    z72_u32 pixels[SAMPLES];
};
static struct status_check checks[STATUS_LAYOUTS][Z72_PHOTO_STATUS_COUNT];
struct osd { const volatile z72_u32 *pixels; z72_u32 width,height; };

/* A DISP page change rebuilds the stock layer over the status row without
 * touching our objects, so they stay valid but unpainted. Repaint for a few
 * GUI passes after the page or a custom DISP preset changes. */
void z72_photo_status_invalidate(void) { invalidated=1; }

/* Starting AF (half-press or AF-ON, the user's or a feature's) can draw over
 * the row. AF state only gates learning and the no-canvas fallback; the
 * repaint itself follows the pixel check below. */
void z72_photo_status_focus_hold(int on) { focus_held=on!=0; }

static int focus_active(void)
{
    return WORD(SHUTTER_HALF) || WORD(AF_ON) || focus_held;
}

/* The live OSD canvas (the layer our sprites are drawn into), read through
 * the uncached alias the native horizon fill also uses. */
static int live_osd(struct osd *out,int evf)
{
    const unsigned short *size=CALL(0x10635147u,const unsigned short *,z72_u32)(0);
    z72_u32 raw=WORD(LIVE_OSD),found=0;
    if (!size || ((z72_u32)size&1u) || (z72_u32)size<0x10020000u) return 0;
    z72_u32 width=size[0],height=size[1];
    if (evf ? !((width==1024 && height==768) || (width==1280 && height==960))
            : !(width==Z72_LCD_WIDTH && height==Z72_LCD_HEIGHT)) return 0;
    if ((raw&3u) || raw<0xbd200000u || raw>0xd0000000u-width*height*4u ||
        !CALL(0x1056a091u,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32 *)(raw,width|(height<<16),0,&found))
        return 0;
    z72_u32 pixels=CALL(0x103c5a7bu,z72_u32,z72_u32)(raw);
    if (!pixels || (pixels&3u)) return 0;
    *out=(struct osd){(const volatile z72_u32 *)pixels,width,height};
    return 1;
}

static int sample_icon(const struct osd *osd,z72_u32 object,z72_u32 *out)
{
    z72_u32 x=WORD(object+0x10)&0xffffu,y=WORD(object+0x10)>>16;
    if (x+Z72_PHOTO_STATUS_SIZE>osd->width || y+Z72_PHOTO_STATUS_SIZE>osd->height) return 0;
    for (z72_u32 i=0;i<SAMPLES;++i) {
        z72_u32 dx=3+6*(i%SAMPLE_GRID),dy=3+6*(i/SAMPLE_GRID);
        out[i]=osd->pixels[(y+dy)*osd->width+x+dx];
    }
    return 1;
}

static int same_samples(const z72_u32 *a,const z72_u32 *b)
{
    for (z72_u32 i=0;i<SAMPLES;++i) if (a[i]!=b[i]) return 0;
    return 1;
}

/* 1 when the icon needs a paint now. osd is null when the canvas cannot be read. */
static int check_icon(struct status_check *check,const struct osd *osd,z72_u32 object,
                      z72_u32 icon,int repaint,int focus)
{
    if (check->icon!=icon) *check=(struct status_check){.icon=icon,.settle=SETTLE_PASSES};
    if (!osd) {
        check->learned=check->settle=0;
        return repaint;
    }
    if (repaint) {
        check->settle=SETTLE_PASSES;
        return 1;
    }
    z72_u32 now[SAMPLES];
    if (!sample_icon(osd,object,now)) return 0;
    if (check->settle && --check->settle) return 0;
    if (!check->learned || (!focus && check->misses>=RELEARN_MISSES)) {
        if (focus) {
            check->settle=1; /* Learn once AF is idle. */
            return 0;
        }
        for (z72_u32 i=0;i<SAMPLES;++i) check->pixels[i]=now[i];
        check->learned=1;
        check->misses=0;
        return 0;
    }
    if (same_samples(now,check->pixels)) {
        check->misses=0;
        return 0;
    }
    /* Overwritten: paint again. A paint that never restores the learned
     * pixels with AF idle means the learned ones were wrong; relearn. */
    if (!focus) ++check->misses;
    check->settle=SETTLE_PASSES;
    return 1;
}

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

static int stock_status_visible(void)
{
    /* These are the only C 1.70 LCD controls that can occupy the row under i.
     * A descriptor may allocate several objects for alternate stock states. */
    static const struct { z72_u32 controls,count; } rows[]={
        {0xb181e59cu,5}, {0xb181f8dcu,2}, {0xb1820894u,3}
    };
    for (z72_u32 i=0;i<sizeof(rows)/sizeof(rows[0]);++i)
        for (z72_u32 j=0;j<rows[i].count;++j) {
            z72_u32 control=rows[i].controls+48*j;
            if (!BYTE(control+1)) continue;
            z72_u32 object=WORD(control+0x24);
            if (ram_range(object,0x4c) && WORD(object+0x48)==LCD_ROOT && WORD(object+0x28)) return 1;
        }
    return 0;
}

static z72_u32 create_sprite(z72_u32 pool,z72_u32 root,z72_u32 slot,z72_u32 icon,
                             z72_u32 x,z72_u32 y)
{
    z72_u32 object=CALL(0x10634623u,z72_u32,z72_u32,z72_u32,z72_u32)(pool,0,slot);
    if (!object) return 0;
    WORD(object)=STATUS_WIDGET_ID+slot-STATUS_SLOT;
    HALF(object+4)=2;
    WORD(object+8)=icon;
    WORD(object+0xc)=0; /* Native atlas bitmap. */
    WORD(object+0x98)=WORD(object+0x10)=x|(y<<16);
    WORD(object+0x9c)=WORD(object+0x14)=(x+Z72_PHOTO_STATUS_SIZE)|((y+Z72_PHOTO_STATUS_SIZE)<<16);
    WORD(object+0x34)=WORD(object+0x3c)=2; /* Direct RGBA foreground and backdrop. */
    WORD(object+0x38)=0xffffffffu;
    WORD(object+0x40)=0; /* Clear the old bitmap before drawing its RGBA asset. */
    WORD(object+0x48)=root;
    CALL(0x1065101bu,void,z72_u32)(object);
    CALL(0x10635cebu,void,z72_u32,z72_u32)(root,object);
    return object;
}

static int update_row(z72_u32 layout,z72_u32 pool,z72_u32 slots,const z72_u32 *icons,int repaint,
                      const struct osd *osd,int focus)
{
    z72_u32 root=layouts[layout].root;
    int dirty=0;
    for (z72_u32 i=0;i<Z72_PHOTO_STATUS_COUNT;++i) {
        z72_u32 slot=STATUS_SLOT+layout*Z72_PHOTO_STATUS_COUNT+i;
        z72_u32 object=WORD(slots+4*slot),icon=icons ? icons[i] : 0;
        if (object && (object!=objects[layout][i] || !ram_range(object,0x140) ||
                       WORD(object)!=STATUS_WIDGET_ID+slot-STATUS_SLOT ||
                       WORD(object+0x48)!=root || WORD(object+0x4c)!=SPRITE_PAINTER)) continue;
        struct status_check *check=&checks[layout][i];
        if (!object && icon) {
            z72_u32 x=layouts[layout].x+(Z72_PHOTO_STATUS_COUNT-1-i)*Z72_PHOTO_STATUS_STEP;
            objects[layout][i]=object=create_sprite(pool,root,slot,icon,x,layouts[layout].y);
            check->icon=0; /* New object: learn afresh. */
        }
        if (!object) continue;
        if (icon && WORD(object+8)!=icon)
            CALL(0x106361c9u,void,z72_u32,z72_u32,z72_u32)(object,icon,0);
        if (!!WORD(object+0x28)!=!!icon) CALL(0x106361b7u,void,z72_u32,z72_u32)(object,icon!=0);
        if (!icon) check->icon=0;
        if (icon && check_icon(check,osd,object,icon,repaint,focus)) {
            WORD(object+0x44)=1;
            WORD(root+0x44)=1;
        }
        dirty|=WORD(object+0x44)!=0;
    }
    return dirty;
}

void z72_photo_status_update(z72_u32 output_before)
{
    z72_u32 output=live_status_output();
    if (!output || output_before!=output || (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=output) {
        last_output=0;
        return;
    }
    z72_u32 icons[Z72_PHOTO_STATUS_COUNT]={0};
    z72_u32 count=0;
    if (!WORD(0xb25519b8u) && !HALF(0xb202c016u)) {
        for (z72_u32 i=0;i<Z72_FEATURE_COUNT && count<Z72_PHOTO_STATUS_COUNT;++i) {
            const struct z72_feature *feature=z72_feature_registry[i];
            if (!feature->photo_status_icon) continue;
            z72_u32 icon=feature->photo_status_icon();
            if (icon) icons[count++]=icon;
        }
    }

    z72_u32 pool=WORD(LIVE_POOL);
    if (!ram_range(pool,12) || HALF(pool+4)<STATUS_SLOT+STATUS_LAYOUTS*Z72_PHOTO_STATUS_COUNT) return;
    z72_u32 slots=WORD(pool+8);
    if (!ram_range(slots,4*(STATUS_SLOT+STATUS_LAYOUTS*Z72_PHOTO_STATUS_COUNT))) return;
    int evf=output==Z72_EVF_OUTPUT;
    z72_u32 orientation=evf ? 0 : z72_lcd_live_orientation();
    if (z72_display_work_pending() || !CALL(0x1052336bu,z72_u32,void)()) return;
    z72_u32 page=CALL(0x1063c7d5u,z72_u32,z72_u32)(PHOTO_LCD_PAGE);
    int focus=focus_active();
    struct osd canvas,*osd=0;
    if ((evf || orientation==Z72_LCD_LANDSCAPE) && live_osd(&canvas,evf)) osd=&canvas;
    /* Without a readable canvas, fall back to a few passes after AF starts or stops. */
    if (page!=last_page || __atomic_exchange_n(&invalidated,0,__ATOMIC_ACQ_REL) ||
        (!osd && focus!=(int)last_focus))
        repaint_passes=REPAINT_PASSES;
    last_focus=focus;
    last_page=page;
    int repaint=last_output!=output || last_orientation!=orientation || repaint_passes;
    if (repaint_passes) --repaint_passes;
    int dirty,restore_stock=0;
    if (evf) {
        dirty=update_row(STATUS_EVF,pool,slots,icons,repaint,osd,focus);
    } else {
        int landscape=orientation==Z72_LCD_LANDSCAPE || orientation==Z72_LCD_INVERTED;
        if (landscape && stock_status_visible()) {
            restore_stock=update_row(STATUS_LCD,pool,slots,0,0,osd,focus);
            dirty=update_row(STATUS_LCD_FALLBACK,pool,slots,icons,repaint,osd,focus) || restore_stock;
        } else {
            dirty=update_row(STATUS_LCD_FALLBACK,pool,slots,0,0,osd,focus);
            dirty|=update_row(STATUS_LCD,pool,slots,icons,repaint,osd,focus);
        }
    }
    last_output=output;
    last_orientation=orientation;
    if (dirty && !z72_display_work_pending() && CALL(0x1052273fu,z72_u32,void)() &&
        !z72_display_work_pending() && live_status_output()==output) {
        CALL(0x105218bbu,void,void)();
        if (restore_stock) CALL(0x10554cf9u,void,void)();
    }
}
