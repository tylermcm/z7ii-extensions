/* SPDX-License-Identifier: MIT */
#include "wide.h"
#include "inline_call.h"
#include "../digital_teleconverter/live_zoom.h"

/* C 1.70 AF profile banks and the cache copied into each new AF request. */
enum {
    WIDE_GEOMETRY_BANKS=2,
    WIDE_GEOMETRY_MODES=12,
    WIDE_GEOMETRY_PROFILES=9,
    WIDE_GEOMETRY_LARGE=4,
    WIDE_GEOMETRY_FIRST=WIDE_GEOMETRY_LARGE*WIDE_GEOMETRY_PROFILES,
    WIDE_GEOMETRY_COUNT=WIDE_GEOMETRY_MODES*WIDE_GEOMETRY_PROFILES,
    WIDE_GEOMETRY_FRAME=0x118da648u,
    WIDE_GEOMETRY_SOURCE_A=0x118da694u,
    WIDE_GEOMETRY_SOURCE_B=0x118db2acu,
    WIDE_GEOMETRY_SLOT_A=0xb1866db0u,
    WIDE_GEOMETRY_SLOT_B=0xb1866db8u,
    WIDE_GEOMETRY_LIVE=0xb23cda64u,
    WIDE_GEOMETRY_CACHE=0xb23cce18u,
    WIDE_FOCUS_BANK=0xb1866d4eu,
    WIDE_FOCUS_MODE=0xb1866d52u,
    WIDE_GEOMETRY_PROFILE=0xb1866d57u,
    WIDE_GEOMETRY_MODE=0xb1866d5du,
    WIDE_GEOMETRY_LOCK=0xb1866d68u
};

struct wide_geometry_rect {
    unsigned short left,top,right,bottom;
};
struct wide_focus_record {
    u32 reference_size;
    struct wide_geometry_rect rect;
};

struct wide_geometry_row {
    struct wide_geometry_rect limits;
    unsigned short width,height,pad_x,pad_y,pitch_x,pitch_y;
    z72_u32 columns,rows;
};

_Static_assert(sizeof(struct wide_geometry_row)==28,"C 1.70 AF profile row layout");

static const struct wide_geometry_row *const wide_geometry_stock[]={
    (const struct wide_geometry_row *)WIDE_GEOMETRY_SOURCE_A,
    (const struct wide_geometry_row *)WIDE_GEOMETRY_SOURCE_B
};
static const z72_u32 wide_geometry_slots[]={WIDE_GEOMETRY_SLOT_A,WIDE_GEOMETRY_SLOT_B};
static struct wide_geometry_row wide_geometry_shadow[2][WIDE_GEOMETRY_BANKS][WIDE_GEOMETRY_COUNT];
/* The tables in use: which copy, whether with another size than the stock one, and
 * whether the crop also applies to the small area. */
static z72_u32 wide_geometry_published,wide_geometry_sized,wide_geometry_small;
static struct wide_focus_record small_focus;
static u32 small_focus_pending;
static const struct z72_inline_site wide_focus_sites[]={
    {.site=0x10353d24u,.original=0xfcc9f7ffu,.continuation=0xaf0178a8u,.island=0x100ffb10u},
    {.site=0x10353fd8u,.original=0xfb6ff7ffu,.continuation=0xae0178a8u,.island=0x100ffb18u}
};
static unsigned wide_focus_hooks;

static void load_wide_focus(const unsigned char *mode,struct wide_focus_record *records)
{
    CALL(0x103536bbu,void,const unsigned char *,struct wide_focus_record *)(mode,records);
    u32 bank=Z72_DISPLAY_BYTE(WIDE_FOCUS_BANK);
    /* Both native mode-change paths load five saved positions before applying the active bank. */
    if (mode[0] || mode[1]!=4 || bank>=5 || WORD(0xb25519b8u) ||
        __atomic_load_n(&small_focus_pending,__ATOMIC_ACQUIRE)!=bank+1) return;
    struct wide_focus_record focus=small_focus;
    u32 expected=bank+1;
    if (__atomic_compare_exchange_n(&small_focus_pending,&expected,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        records[bank]=focus;
}

void wide_geometry_cancel_focus_transfer(void)
{
    __atomic_store_n(&small_focus_pending,0,__ATOMIC_RELEASE);
}

static z72_u32 wide_geometry_row_valid(const struct wide_geometry_row *row)
{
    return row->width && row->height && row->pitch_x && row->pitch_y &&
           row->columns && row->rows && row->limits.left<row->limits.right &&
           row->limits.top<row->limits.bottom;
}

int wide_af_scaled_extent(int stock,int steps,int extent)
{
    if (steps<=(int)WIDE_FIXED_MAX)
        return stock*steps/(int)WIDE_STOCK;
    int base=stock*(int)WIDE_FIXED_MAX/(int)WIDE_STOCK;
    if (base>=extent) return extent;
    return base+(extent-base)*(steps-(int)WIDE_FIXED_MAX)/
        (int)(WIDE_MAX-WIDE_FIXED_MAX);
}

int wide_af_fit_start(int start,int low,int high)
{
    if (start<low) return low;
    return start>high ? high : start;
}

int wide_af_cropped_extent(int size,int stock,u32 crop)
{
    int cropped=crop==ZOOM_2_0 ? size/2 : crop==ZOOM_1_4 ? size*5/7 : size;
    int least=stock*(int)WIDE_MIN/(int)WIDE_STOCK;
    if (cropped>=least) return cropped;
    return size<least ? size : least;
}

/* Smaller around the same center, in every position of the area. */
static void wide_geometry_crop_axis(int cropped,unsigned short *low,unsigned short *high,unsigned short *size)
{
    int inset=(*size-cropped)/2;
    *low+=inset;
    *high-=*size-cropped-inset;
    *size=cropped;
}

static void wide_geometry_crop_row(struct wide_geometry_row *row,int stock_width,int stock_height,u32 crop)
{
    if (!crop || !wide_geometry_row_valid(row)) return;
    wide_geometry_crop_axis(wide_af_cropped_extent(row->width,stock_width,crop),
                            &row->limits.left,&row->limits.right,&row->width);
    wide_geometry_crop_axis(wide_af_cropped_extent(row->height,stock_height,crop),
                            &row->limits.top,&row->limits.bottom,&row->height);
}

static void wide_geometry_scale_axis(int steps,int extent,int resized,unsigned short *low,
                                     unsigned short *high,unsigned short *size,
                                     unsigned short *pitch,z72_u32 *count)
{
    int start=*low+*size/2-resized/2;
    int end=*high+resized-*size+start-*low;
    if (steps>(int)WIDE_FIXED_MAX) {
        int available=extent-resized;
        int intervals=(int)*count-1;
        /* Native requests derive each origin from the first origin and pitch. */
        if (available<intervals) {
            *count=1;
            *pitch=1; /* The native row validity check requires a nonzero pitch. */
            intervals=0;
        } else if (intervals && *pitch*intervals>available) {
            int fitted_pitch;
            __asm__ (".arch_extension idiv\n\tudiv %0,%1,%2"
                     : "=r"(fitted_pitch) : "r"(available),"r"(intervals));
            *pitch=fitted_pitch;
        }
        int travel=*pitch*intervals;
        start=wide_af_fit_start(start,0,available-travel);
        end=start+resized+travel;
    }
    *low=start;
    *high=end;
    *size=resized;
}

static void wide_geometry_scale_row(struct wide_geometry_row *out,const struct wide_geometry_row *stock,
                                    int width,int height,u32 crop)
{
    if (!wide_geometry_row_valid(out)) return;
    const unsigned short *frame=(const unsigned short *)WIDE_GEOMETRY_FRAME;
    /* Profile 3 is the small area. Only borrow its extents: the subject
     * request remains profile 4, including its center grid and cursor range. */
    const struct wide_geometry_row *small=stock-WIDE_GEOMETRY_PROFILES;
    const struct wide_geometry_row *base=width==WIDE_SMALL_SIZE ? small : stock;
    int w=width==WIDE_SMALL_SIZE ? small->width : wide_af_scaled_extent(out->width,width,frame[0]);
    int h=width==WIDE_SMALL_SIZE ? small->height : wide_af_scaled_extent(out->height,height,frame[1]);
    wide_geometry_scale_axis(width,frame[0],w,&out->limits.left,&out->limits.right,
                             &out->width,&out->pitch_x,&out->columns);
    wide_geometry_scale_axis(height,frame[1],h,&out->limits.top,&out->limits.bottom,
                             &out->height,&out->pitch_y,&out->rows);
    wide_geometry_crop_row(out,base->width,base->height,crop);
}

static int scaled_pixels(unsigned pixels,unsigned small,unsigned large)
{
    unsigned value=pixels*small+large/2;
    __asm__ (".arch_extension idiv\n\tudiv %0,%1,%2" : "=r"(value) : "r"(value),"r"(large));
    return value;
}

int wide_small_display_size(int width,int height,short *w,short *h)
{
    u32 p=Z72_DISPLAY_BYTE(WIDE_GEOMETRY_PROFILE);
    if (p>=WIDE_GEOMETRY_PROFILES) return 0;
    const volatile struct wide_geometry_row *live=(const volatile struct wide_geometry_row *)WIDE_GEOMETRY_LIVE+p;
    for (u32 bank=0;bank<WIDE_GEOMETRY_BANKS;++bank) {
        const struct wide_geometry_row *large=&wide_geometry_stock[bank][WIDE_GEOMETRY_FIRST+p];
        const struct wide_geometry_row *small=large-WIDE_GEOMETRY_PROFILES;
        /* With any crop: the area can change just before its crop is published. */
        u32 crop=ZOOM_OFF;
        while (crop<ZOOM_STEPS && (live->width!=wide_af_cropped_extent(small->width,small->width,crop) ||
                                   live->height!=wide_af_cropped_extent(small->height,small->height,crop))) ++crop;
        if (!large->width || !large->height || crop==ZOOM_STEPS) continue;
        *w=scaled_pixels(width,small->width,large->width);
        *h=scaled_pixels(height,small->height,large->height);
        return *w>=4 && *h>=4;
    }
    return 0;
}

static z72_u32 wide_geometry_match(const volatile struct wide_geometry_row *a,
                                  const struct wide_geometry_row *b)
{
    return a->limits.left==b->limits.left && a->limits.top==b->limits.top &&
           a->limits.right==b->limits.right && a->limits.bottom==b->limits.bottom &&
           a->width==b->width && a->height==b->height && a->pad_x==b->pad_x &&
           a->pad_y==b->pad_y && a->pitch_x==b->pitch_x && a->pitch_y==b->pitch_y &&
           a->columns==b->columns && a->rows==b->rows;
}

z72_u32 wide_geometry_ready(void)
{
    return WORD(0x103a573cu)==WIDE_GEOMETRY_FRAME && WORD(0x10354834u)==0xb23cd674u &&
           WORD(WIDE_GEOMETRY_FRAME)==(8256u|(5504u<<16)) &&
           WORD(0x10353eecu)==WIDE_GEOMETRY_CACHE &&
           wide_geometry_stock[0][WIDE_GEOMETRY_FIRST].width==2244 &&
           wide_geometry_stock[0][WIDE_GEOMETRY_FIRST].height==1503 &&
           wide_geometry_stock[1][WIDE_GEOMETRY_FIRST+4].width==2486 &&
           wide_geometry_stock[1][WIDE_GEOMETRY_FIRST+4].height==1681;
}

static void wide_geometry_update_cache(z72_u32 mode,const struct wide_geometry_row *old,
                                       const struct wide_geometry_row *next)
{
    volatile struct wide_geometry_rect *live=(volatile struct wide_geometry_rect *)WIDE_GEOMETRY_CACHE;
    struct wide_geometry_rect rect=*live;
    if (*(const volatile unsigned char *)WIDE_GEOMETRY_MODE!=mode ||
        !wide_geometry_row_valid(old) || rect.right<rect.left || rect.bottom<rect.top ||
        rect.right-rect.left!=old->width || rect.bottom-rect.top!=old->height)
        return;

    rect.left=wide_af_fit_start(rect.left+old->width/2-next->width/2,
                               next->limits.left,next->limits.right-next->width);
    rect.top=wide_af_fit_start(rect.top+old->height/2-next->height/2,
                              next->limits.top,next->limits.bottom-next->height);
    rect.right=rect.left+next->width;
    rect.bottom=rect.top+next->height;
    *live=rect;
}

static void wide_geometry_update_live(volatile struct wide_geometry_row *live,
                                      const struct wide_geometry_row *next)
{
    /* Special-mode readers can inspect the table outside the AF geometry lock. */
    if (next->width<live->width) live->width=next->width;
    if (next->height<live->height) live->height=next->height;
    if (next->columns<live->columns) live->columns=next->columns;
    if (next->rows<live->rows) live->rows=next->rows;
    if (next->pitch_x<live->pitch_x) live->pitch_x=next->pitch_x;
    if (next->pitch_y<live->pitch_y) live->pitch_y=next->pitch_y;
    __asm__ volatile("dmb sy" ::: "memory");
    live->limits=next->limits;
    __asm__ volatile("dmb sy" ::: "memory");
    live->pitch_x=next->pitch_x;
    live->pitch_y=next->pitch_y;
    live->columns=next->columns;
    live->rows=next->rows;
    live->width=next->width;
    live->height=next->height;
}

/* The row of each profile now in use, and the native one it was made from. */
struct wide_geometry_rows {
    const struct wide_geometry_row *before[WIDE_GEOMETRY_PROFILES],*stock[WIDE_GEOMETRY_PROFILES];
};

static z72_u32 wide_geometry_find(struct wide_geometry_rows *rows,z72_u32 mode,z72_u32 published)
{
    z72_u32 found=0;
    for (z72_u32 p=0;p<WIDE_GEOMETRY_PROFILES;++p) {
        const z72_u32 index=mode*WIDE_GEOMETRY_PROFILES+p;
        const volatile struct wide_geometry_row *live=
            (const volatile struct wide_geometry_row *)WIDE_GEOMETRY_LIVE+index-WIDE_GEOMETRY_FIRST;
        rows->before[p]=rows->stock[p]=0;
        for (z72_u32 bank=0;bank<WIDE_GEOMETRY_BANKS;++bank) {
            const struct wide_geometry_row *native=&wide_geometry_stock[bank][index];
            const struct wide_geometry_row *shadow=&wide_geometry_shadow[published==2][bank][index];
            if (published && wide_geometry_match(live,shadow)) {
                rows->before[p]=shadow;
                rows->stock[p]=native;
                break;
            }
            if (wide_geometry_match(live,native)) {
                rows->before[p]=rows->stock[p]=native;
                break;
            }
        }
        found+=rows->stock[p]!=0;
    }
    return found==WIDE_GEOMETRY_PROFILES;
}

static void wide_geometry_resize(struct wide_geometry_row *row,const struct wide_geometry_row *stock,z72_u32 mode,
                                 z72_u32 width,z72_u32 height,z72_u32 crop)
{
    if (mode==WIDE_GEOMETRY_LARGE) wide_geometry_scale_row(row,stock,width,height,crop);
    else wide_geometry_crop_row(row,stock->width,stock->height,crop);
}

static u32 divide(u32 dividend,u32 divisor)
{
    u32 result;
    __asm__ (".arch_extension idiv\n\tudiv %0,%1,%2" : "=r"(result) : "r"(dividend),"r"(divisor));
    return result;
}

static int align_focus_axis(unsigned short *low,unsigned short *high,u32 position,
                            u32 size,u32 pitch,u32 count,u32 extent)
{
    u32 travel=pitch*(count-1);
    if (position+size>extent || travel+size>extent) return 0;
    u32 overflow=position+travel+size>extent ? position+travel+size-extent : 0;
    u32 first=divide(overflow+pitch-1,pitch);
    u32 last=divide(position,pitch);
    if (last>=count) last=count-1;
    if (first>last) return 0;
    u32 preferred=position>*low ? divide(position-*low+pitch/2,pitch) : 0;
    u32 index=wide_af_fit_start(preferred,first,last);
    *low=position-index*pitch;
    *high=*low+travel+size;
    return 1;
}

static int align_small_focus(struct wide_geometry_row *row,const struct wide_focus_record *focus)
{
    const unsigned short *frame=(const unsigned short *)WIDE_GEOMETRY_FRAME;
    return focus->rect.right==(u32)focus->rect.left+row->width &&
        focus->rect.bottom==(u32)focus->rect.top+row->height &&
        align_focus_axis(&row->limits.left,&row->limits.right,focus->rect.left,
            row->width,row->pitch_x,row->columns,frame[0]) &&
        align_focus_axis(&row->limits.top,&row->limits.bottom,focus->rect.top,
            row->height,row->pitch_y,row->rows,frame[1]);
}

static z72_u32 wide_geometry_apply(z72_u32 width,z72_u32 height,z72_u32 crop,int transfer)
{
    enum { SMALL=WIDE_GEOMETRY_LARGE-1 };
    const z72_u32 sized=width!=WIDE_STOCK || height!=WIDE_STOCK,scaled=sized || crop;
    if (!scaled && !wide_geometry_published) return 0;
    if (!WORD(WIDE_GEOMETRY_LOCK) ||
        !CALL(0x10360f2fu,z72_u32,z72_u32,z72_u32)(WIDE_GEOMETRY_LOCK,0)) return 1;

    z72_u32 result=1;
    const z72_u32 published=wide_geometry_published;
    const z72_u32 previous=published==2;
    const z72_u32 next_copy=published==1;
    struct wide_geometry_rows rows[2]; /* Small, large. */

    for (z72_u32 bank=0;bank<WIDE_GEOMETRY_BANKS;++bank) {
        z72_u32 source=WORD(wide_geometry_slots[bank]);
        if (scaled && source!=(z72_u32)wide_geometry_stock[bank] &&
            (!published || source!=(z72_u32)wide_geometry_shadow[previous][bank]))
            goto done;
    }
    if (!wide_geometry_find(&rows[1],WIDE_GEOMETRY_LARGE,published) && scaled) goto done;
    /* The native small area only takes part in the crop. If its table is not
     * as expected, it keeps its size and the rest still works. */
    const z72_u32 small_crop=wide_geometry_find(&rows[0],SMALL,published) ? crop : ZOOM_OFF;

    /* The native request builder records the active profile at 0x103541ca. */
    z72_u32 active_profile=*(const volatile unsigned char *)WIDE_GEOMETRY_PROFILE;
    const struct wide_geometry_row *const *stock=rows[1].stock;
    struct wide_geometry_row aligned;
    struct wide_focus_record focus;
    u32 focus_bank=0;
    if (transfer) {
        focus_bank=Z72_DISPLAY_BYTE(WIDE_FOCUS_BANK);
        /* A teleconverter crop alone is no obstacle: it applies to both areas. */
        if (wide_geometry_sized || Z72_DISPLAY_BYTE(WIDE_FOCUS_MODE)!=3 ||
            active_profile>=WIDE_GEOMETRY_PROFILES || !stock[active_profile] || focus_bank>=5) goto done;
        focus=*(const volatile struct wide_focus_record *)(WIDE_GEOMETRY_CACHE-4);
        aligned=*stock[active_profile];
        if (!focus.reference_size || !wide_geometry_row_valid(&aligned)) goto done;
        wide_geometry_scale_row(&aligned,stock[active_profile],width,height,crop);
        /* Keep the L grid dimensions and move its origin so the S focus
         * point is an exact grid point, including when it starts near an edge. */
        if (!align_small_focus(&aligned,&focus)) goto done;
    }
    for (z72_u32 mode=SMALL;mode<=WIDE_GEOMETRY_LARGE;++mode) {
        const struct wide_geometry_rows *known=&rows[mode-SMALL];
        volatile struct wide_geometry_row *live=
            (volatile struct wide_geometry_row *)WIDE_GEOMETRY_LIVE-(WIDE_GEOMETRY_LARGE-mode)*WIDE_GEOMETRY_PROFILES;
        for (z72_u32 p=0;p<WIDE_GEOMETRY_PROFILES;++p) {
            if (!known->stock[p] || !wide_geometry_row_valid(known->stock[p])) continue;
            struct wide_geometry_row next=*known->stock[p];
            wide_geometry_resize(&next,known->stock[p],mode,width,height,mode==SMALL ? small_crop : crop);
            if (transfer && mode==WIDE_GEOMETRY_LARGE && p==active_profile) next=aligned;
            if (mode==SMALL && wide_geometry_match(&live[p],&next)) continue;
            if (p==active_profile) wide_geometry_update_cache(mode,known->before[p],&next);
            wide_geometry_update_live(&live[p],&next);
        }
    }
    for (z72_u32 bank=0;bank<WIDE_GEOMETRY_BANKS;++bank) {
        if (scaled) {
            /* Build away from the source pointers already published to the native copier. */
            struct wide_geometry_row *copy=wide_geometry_shadow[next_copy][bank];
            CALL(0x10360facu,void,void *,const void *,z72_u32)(
                copy,wide_geometry_stock[bank],sizeof(wide_geometry_shadow[next_copy][bank]));
            for (z72_u32 mode=SMALL;mode<=WIDE_GEOMETRY_LARGE;++mode)
                for (z72_u32 p=0;p<WIDE_GEOMETRY_PROFILES;++p) {
                    z72_u32 index=mode*WIDE_GEOMETRY_PROFILES+p;
                    wide_geometry_resize(&copy[index],&wide_geometry_stock[bank][index],mode,width,height,
                                         mode==SMALL ? small_crop : crop);
                    if (transfer && mode==WIDE_GEOMETRY_LARGE && p==active_profile &&
                        stock[p]==&wide_geometry_stock[bank][index]) copy[index]=aligned;
                }
            __asm__ volatile("dmb sy" ::: "memory");
            WORD(wide_geometry_slots[bank])=(z72_u32)copy;
        } else if (published &&
                   WORD(wide_geometry_slots[bank])==(z72_u32)wide_geometry_shadow[previous][bank]) {
            WORD(wide_geometry_slots[bank])=(z72_u32)wide_geometry_stock[bank];
        }
    }
    wide_geometry_published=scaled ? next_copy+1 : 0;
    wide_geometry_sized=sized;
    wide_geometry_small=small_crop!=ZOOM_OFF;
    /* A focus rectangle that still waits only fits the rows it was taken with. */
    if (transfer) small_focus=focus;
    __atomic_store_n(&small_focus_pending,transfer ? focus_bank+1 : 0,__ATOMIC_RELEASE);
    result=0;

done:
    CALL(0x10360f13u,void,z72_u32)(WIDE_GEOMETRY_LOCK);
    return result;
}

/* Only a memory read: the display task asks for it with every box. */
u32 wide_af_area(void) { return Z72_DISPLAY_BYTE(WIDE_GEOMETRY_MODE); }
z72_u32 wide_geometry_small_cropped(void) { return wide_geometry_small; }

z72_u32 wide_geometry_set(z72_u32 width_steps,z72_u32 height_steps,z72_u32 crop)
{
    if (crop>=ZOOM_STEPS) return 1;
    if (width_steps==WIDE_SMALL_SIZE && !height_steps) {
        for (u32 bank=0;bank<WIDE_GEOMETRY_BANKS;++bank)
            for (u32 p=0;p<WIDE_GEOMETRY_PROFILES;++p) {
                const struct wide_geometry_row *large=&wide_geometry_stock[bank][WIDE_GEOMETRY_FIRST+p];
                if (wide_geometry_row_valid(large) && !wide_geometry_row_valid(large-WIDE_GEOMETRY_PROFILES)) return 1;
            }
        return wide_geometry_apply(width_steps,height_steps,crop,0);
    }
    if (width_steps<WIDE_MIN || width_steps>WIDE_MAX ||
        height_steps<WIDE_MIN || height_steps>WIDE_MAX) return 1;
    return wide_geometry_apply(width_steps,height_steps,crop,0);
}

int wide_geometry_transfer_small(u32 crop)
{
    while (wide_focus_hooks<sizeof(wide_focus_sites)/sizeof(*wide_focus_sites)) {
        if (z72_inline_call_install(&wide_focus_sites[wide_focus_hooks],(u32)load_wide_focus)!=Z72_INLINE_READY)
            return 0;
        ++wide_focus_hooks;
    }
    return !wide_geometry_apply(WIDE_SMALL_SIZE,0,crop,1);
}

z72_u32 wide_geometry_clear(void)
{
    wide_geometry_cancel_focus_transfer();
    return wide_geometry_apply(WIDE_STOCK,WIDE_STOCK,ZOOM_OFF,0);
}
