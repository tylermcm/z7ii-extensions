/* SPDX-License-Identifier: MIT */
#include "photo_status.h"
#include "features.h"
#include "photo_capture_state.h"
#include "diagnostics.h"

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
static z72_u32 last_output,last_orientation,last_page,repaint_passes;
static volatile z72_u32 invalidated;
enum { PHOTO_LCD_PAGE=0x3b15u, REPAINT_PASSES=8u };

/* A DISP page change rebuilds the stock layer over the status row without
 * touching our objects, so they stay valid but unpainted. Repaint for a few
 * GUI passes after the page or a custom DISP preset changes. */
void z72_photo_status_invalidate(void) { invalidated=1; }

/* Kept for callers; build 04/05 repainted on AF and made the icon flash. */
static volatile z72_u32 focus_held;
void z72_photo_status_focus_hold(int on) { focus_held=on!=0; }

/* Probe: which live-pool objects overlap the status row when AF starts.
 * Snapshot 0 with AF idle, 1 on the first pass with AF active, 2 ten passes
 * later. Read-only; reported through the diagnostics export. */
enum { PROBE_SHOTS=3, PROBE_ITEMS=12, PROBE_LATE=10, PROBE_SHUTTER_HALF=0xb18698e4u, PROBE_AF_ON=0xb18698f4u };
struct probe_item { z72_u32 slot,id,root,visible,icon,top_left,bottom_right,painter,dirty; };
struct probe_shot { z72_u32 taken,layout,focus,count,total,ours_visible,ours_dirty; struct probe_item items[PROBE_ITEMS]; };
static struct probe_shot probe[PROBE_SHOTS];
static z72_u32 probe_passes,probe_events;

static int ram_range(z72_u32 address,z72_u32 bytes);
static void probe_take(struct probe_shot *shot,z72_u32 layout,z72_u32 pool,z72_u32 slots,z72_u32 focus)
{
    z72_u32 x0=layouts[layout].x,y0=layouts[layout].y;
    z72_u32 x1=x0+Z72_PHOTO_STATUS_WIDTH,y1=y0+Z72_PHOTO_STATUS_SIZE;
    z72_u32 total=HALF(pool+4),count=0,hits=0;
    if (total>4096) total=4096;
    shot->ours_visible=shot->ours_dirty=0;
    for (z72_u32 slot=0;slot<total;++slot) {
        z72_u32 object=WORD(slots+4*slot);
        if (!ram_range(object,0xa0)) continue;
        z72_u32 tl=WORD(object+0x10),br=WORD(object+0x14);
        z72_u32 ox0=tl&0xffffu,oy0=tl>>16,ox1=br&0xffffu,oy1=br>>16;
        if (ox1<=ox0 || oy1<=oy0 || ox0>=x1 || ox1<=x0 || oy0>=y1 || oy1<=y0) continue;
        if (slot>=STATUS_SLOT && slot<STATUS_SLOT+STATUS_LAYOUTS*Z72_PHOTO_STATUS_COUNT) {
            shot->ours_visible|=(WORD(object+0x28)!=0)<<(slot-STATUS_SLOT);
            shot->ours_dirty|=(WORD(object+0x44)!=0)<<(slot-STATUS_SLOT);
            continue;
        }
        ++hits;
        if (count<PROBE_ITEMS) shot->items[count++]=(struct probe_item){slot,WORD(object),WORD(object+0x48),
            WORD(object+0x28),WORD(object+8),tl,br,WORD(object+0x4c),WORD(object+0x44)};
    }
    shot->layout=layout; shot->focus=focus; shot->count=count; shot->total=hits; shot->taken=1;
}

static void probe_step(z72_u32 layout,z72_u32 pool,z72_u32 slots,int shown)
{
    z72_u32 focus=(WORD(PROBE_SHUTTER_HALF)?1u:0u)|(WORD(PROBE_AF_ON)?2u:0u)|(focus_held?4u:0u);
    if (!shown) { probe_passes=0; return; }
    if (!focus) {
        if (probe_passes) ++probe_events;
        probe_passes=0;
        if (!probe[0].taken || probe[0].layout!=layout) probe_take(&probe[0],layout,pool,slots,0);
        return;
    }
    ++probe_passes;
    if (probe_passes==1) probe_take(&probe[1],layout,pool,slots,focus);
    else if (probe_passes==PROBE_LATE) probe_take(&probe[2],layout,pool,slots,focus);
}

static void probe_key(char *out,z72_u32 shot,z72_u32 item,const char *name)
{
    char *p=out;
    *p++='p'; *p++=(char)('0'+shot);
    if (item!=~0u) { *p++='_'; if (item>=10) *p++=(char)('0'+item/10); *p++=(char)('0'+item%10); }
    *p++='_';
    while (*name) *p++=*name++;
    *p=0;
}

void z72_photo_status_report(struct z72_diagnostic_log *log)
{
    char key[32];
    z72_diagnostics_u32(log,"status_probe_af_starts",probe_events);
    for (z72_u32 s=0;s<PROBE_SHOTS;++s) {
        const struct probe_shot *shot=&probe[s];
        probe_key(key,s,~0u,"taken"); z72_diagnostics_u32(log,key,shot->taken);
        if (!shot->taken) continue;
        probe_key(key,s,~0u,"layout"); z72_diagnostics_u32(log,key,shot->layout);
        probe_key(key,s,~0u,"focus"); z72_diagnostics_u32(log,key,shot->focus);
        probe_key(key,s,~0u,"overlaps"); z72_diagnostics_u32(log,key,shot->total);
        probe_key(key,s,~0u,"ours_visible"); z72_diagnostics_u32(log,key,shot->ours_visible);
        probe_key(key,s,~0u,"ours_dirty"); z72_diagnostics_u32(log,key,shot->ours_dirty);
        for (z72_u32 i=0;i<shot->count;++i) {
            const struct probe_item *it=&shot->items[i];
            probe_key(key,s,i,"slot"); z72_diagnostics_u32(log,key,it->slot);
            probe_key(key,s,i,"id"); z72_diagnostics_u32(log,key,it->id);
            probe_key(key,s,i,"root"); z72_diagnostics_u32(log,key,it->root);
            probe_key(key,s,i,"visible"); z72_diagnostics_u32(log,key,it->visible);
            probe_key(key,s,i,"icon"); z72_diagnostics_u32(log,key,it->icon);
            probe_key(key,s,i,"tl"); z72_diagnostics_u32(log,key,it->top_left);
            probe_key(key,s,i,"br"); z72_diagnostics_u32(log,key,it->bottom_right);
            probe_key(key,s,i,"painter"); z72_diagnostics_u32(log,key,it->painter);
            probe_key(key,s,i,"dirty"); z72_diagnostics_u32(log,key,it->dirty);
        }
    }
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

static int update_row(z72_u32 layout,z72_u32 pool,z72_u32 slots,const z72_u32 *icons,int repaint)
{
    z72_u32 root=layouts[layout].root;
    int dirty=0;
    for (z72_u32 i=0;i<Z72_PHOTO_STATUS_COUNT;++i) {
        z72_u32 slot=STATUS_SLOT+layout*Z72_PHOTO_STATUS_COUNT+i;
        z72_u32 object=WORD(slots+4*slot),icon=icons ? icons[i] : 0;
        if (object && (object!=objects[layout][i] || !ram_range(object,0x140) ||
                       WORD(object)!=STATUS_WIDGET_ID+slot-STATUS_SLOT ||
                       WORD(object+0x48)!=root || WORD(object+0x4c)!=SPRITE_PAINTER)) continue;
        if (!object && icon) {
            z72_u32 x=layouts[layout].x+(Z72_PHOTO_STATUS_COUNT-1-i)*Z72_PHOTO_STATUS_STEP;
            objects[layout][i]=object=create_sprite(pool,root,slot,icon,x,layouts[layout].y);
        }
        if (!object) continue;
        if (icon && WORD(object+8)!=icon)
            CALL(0x106361c9u,void,z72_u32,z72_u32,z72_u32)(object,icon,0);
        if (!!WORD(object+0x28)!=!!icon) CALL(0x106361b7u,void,z72_u32,z72_u32)(object,icon!=0);
        if (icon && repaint) {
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
    if (page!=last_page || __atomic_exchange_n(&invalidated,0,__ATOMIC_ACQ_REL)) repaint_passes=REPAINT_PASSES;
    last_page=page;
    int repaint=last_output!=output || last_orientation!=orientation || repaint_passes;
    if (repaint_passes) --repaint_passes;
    int dirty,restore_stock=0;
    if (evf) {
        dirty=update_row(STATUS_EVF,pool,slots,icons,repaint);
    } else {
        int landscape=orientation==Z72_LCD_LANDSCAPE || orientation==Z72_LCD_INVERTED;
        if (landscape && stock_status_visible()) {
            restore_stock=update_row(STATUS_LCD,pool,slots,0,0);
            dirty=update_row(STATUS_LCD_FALLBACK,pool,slots,icons,repaint) || restore_stock;
        } else {
            dirty=update_row(STATUS_LCD_FALLBACK,pool,slots,0,0);
            dirty|=update_row(STATUS_LCD,pool,slots,icons,repaint);
        }
    }
    {
        z72_u32 layout=evf ? STATUS_EVF : STATUS_LCD;
        if (!evf && (orientation==Z72_LCD_LANDSCAPE || orientation==Z72_LCD_INVERTED) && stock_status_visible())
            layout=STATUS_LCD_FALLBACK;
        probe_step(layout,pool,slots,icons[0]!=0);
    }
    last_output=output;
    last_orientation=orientation;
    if (dirty && !z72_display_work_pending() && CALL(0x1052273fu,z72_u32,void)() &&
        !z72_display_work_pending() && live_status_output()==output) {
        CALL(0x105218bbu,void,void)();
        if (restore_stock) CALL(0x10554cf9u,void,void)();
    }
}
