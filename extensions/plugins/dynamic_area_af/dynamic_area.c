/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "diagnostics.h"
#include "host_version.h"
#include "inline_call.h"
#include "icons.h"

typedef z72_u32 u32;
#define WORD(a) (*(const volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    PHOTO_FOCUS=0x56b, PHOTO_AREA=0x56c, AF_C=2, DYNAMIC_AREA=2, DYNAMIC_ROW=2,
    MOVIE_STATE=0xb25519b8u, FRAME_CONTROL=0xb18636b8u, FRAME_DYNAMIC=1,
    STOCK_FALLBACK_SIZE=0xb186362eu
};
enum {
    SMALL_RADIUS=2, MEDIUM_RADIUS=3, LARGE_RADIUS=4,
    SMALL_SIDE=2*SMALL_RADIUS+1
};

struct phase_point { short x,y; };
struct phase_rect { short left,top,right,bottom; };

/* AF stage 3 prepares the first phase-stream candidate window. Stage 4
 * intersects that window with the bounds of the native dynamic fallback. */
static const struct z72_inline_site prepare_window={
    .site=0x1025e89eu,.original=0xf81ff149u,.continuation=0x1014f8d8u,.island=0x100ffc00u
};
static const struct z72_inline_site select_window={
    .site=0x1025ad38u,.original=0xfdd2f14cu,.continuation=0xf106aa10u,.island=0x100ffc08u
};

static u32 active_radius;
static u32 resume; /* M or L again once a temporary area is over. GUI task only. */
static enum z72_inline_result prepare_status,select_status;
static u32 medium_prepare_frames,medium_select_frames,medium_display_frames;

static void assist_rectangle(const struct phase_point *center,const struct phase_point *size,
                             struct phase_rect *rect,u32 *expansions)
{
    const u32 control=WORD(FRAME_CONTROL);
    u32 radius=__atomic_load_n(&active_radius,__ATOMIC_ACQUIRE);
    const struct phase_point expanded={2*radius+1,2*radius+1};
    if (radius && !WORD(MOVIE_STATE) && control &&
        WORD(control+8u)==AF_C && WORD(control+0x10u)==FRAME_DYNAMIC &&
        size->x==SMALL_SIDE && size->y==SMALL_SIDE) {
        size=&expanded;
        if (radius==MEDIUM_RADIUS) __atomic_fetch_add(expansions,1u,__ATOMIC_RELAXED);
    }
    CALL(0x103a78e1u,void,const struct phase_point *,const struct phase_point *,struct phase_rect *)(
        center,size,rect);
}

static void prepare_rectangle(const struct phase_point *center,const struct phase_point *size,struct phase_rect *rect)
{
    assist_rectangle(center,size,rect,&medium_prepare_frames);
}

static void select_rectangle(const struct phase_point *center,const struct phase_point *size,struct phase_rect *rect)
{
    assist_rectangle(center,size,rect,&medium_select_frames);
}

static void install(void)
{
    if (__atomic_load_n(&prepare_status,__ATOMIC_RELAXED)==Z72_INLINE_BUSY) {
        enum z72_inline_result status=z72_inline_call_install(&prepare_window,(u32)prepare_rectangle);
        __atomic_store_n(&prepare_status,status,__ATOMIC_RELAXED);
    }
    if (__atomic_load_n(&prepare_status,__ATOMIC_RELAXED)==Z72_INLINE_READY &&
        __atomic_load_n(&select_status,__ATOMIC_RELAXED)==Z72_INLINE_BUSY) {
        enum z72_inline_result status=z72_inline_call_install(&select_window,(u32)select_rectangle);
        __atomic_store_n(&select_status,status,__ATOMIC_RELAXED);
    }
}

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }

static int available(u32 bank)
{
    return bank==Z72_AF_PHOTO && __atomic_load_n(&prepare_status,__ATOMIC_RELAXED)==Z72_INLINE_READY &&
        __atomic_load_n(&select_status,__ATOMIC_RELAXED)==Z72_INLINE_READY &&
        z72_af_bank()==Z72_AF_PHOTO && property(PHOTO_FOCUS)==AF_C;
}

static int select_radius(u32 bank,u32 radius)
{
    if (!available(bank)) return 0;
    if (property(PHOTO_AREA)!=DYNAMIC_AREA)
        CALL(0x1063c7e1u,void,u32,u32)(PHOTO_AREA,DYNAMIC_AREA);
    if (property(PHOTO_AREA)!=DYNAMIC_AREA) return 0;
    resume=0;
    __atomic_store_n(&active_radius,radius,__ATOMIC_RELEASE);
    return 1;
}

static int leave(u32 bank)
{
    if (bank!=Z72_AF_PHOTO) return 1;
    resume=0;
    __atomic_store_n(&active_radius,0u,__ATOMIC_RELEASE);
    return 1;
}

static int expanded_active(u32 bank)
{
    return available(bank) && property(PHOTO_AREA)==DYNAMIC_AREA;
}

static int select_medium(u32 bank) { return select_radius(bank,MEDIUM_RADIUS); }
static int select_large(u32 bank) { return select_radius(bank,LARGE_RADIUS); }

static int selected_medium(u32 bank)
{
    return __atomic_load_n(&active_radius,__ATOMIC_ACQUIRE)==MEDIUM_RADIUS && expanded_active(bank);
}

static int selected_large(u32 bank)
{
    return __atomic_load_n(&active_radius,__ATOMIC_ACQUIRE)==LARGE_RADIUS && expanded_active(bank);
}

static int selected_small(void)
{
    return property(PHOTO_AREA)==DYNAMIC_AREA && property(PHOTO_FOCUS)==AF_C && z72_af_bank()==Z72_AF_PHOTO;
}

static void update(void)
{
    install();
    if (z72_photo_af_temporary()) {
        const u32 radius=__atomic_exchange_n(&active_radius,0u,__ATOMIC_ACQ_REL);
        if (radius) resume=radius;
        return;
    }
    if (resume) {
        const u32 radius=resume;
        resume=0;
        if (property(PHOTO_AREA)==DYNAMIC_AREA) __atomic_store_n(&active_radius,radius,__ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&active_radius,__ATOMIC_ACQUIRE) && !expanded_active(Z72_AF_PHOTO))
        leave(Z72_AF_PHOTO);
}

static int prepare(void)
{
    if (z72_host_detect()!=Z72_HOST_R5 || *(const volatile unsigned short *)STOCK_FALLBACK_SIZE!=SMALL_SIDE ||
        *(const volatile unsigned short *)(STOCK_FALLBACK_SIZE+2u)!=SMALL_SIDE) {
        prepare_status=Z72_INLINE_MISMATCH;
        select_status=Z72_INLINE_MISMATCH;
    }
    return 1;
}

static u32 backing_row(u32 bank) { (void)bank; return DYNAMIC_ROW; }

/* 106dce5e packs the center first, then the enabled dots. Coordinates
 * have already been translated to the viewport by 106dccbc. Measure in
 * half pixels so unequal center/dot sizes do not shift the primary point. */
static int dot_origin(int primary,int extent,int dot,int size,int radius)
{
    int delta=2*(dot-primary)+size-extent;
    int offset=delta*(radius-SMALL_RADIUS);
    return dot+(offset+(offset<0 ? -SMALL_RADIUS : SMALL_RADIUS))/(2*SMALL_RADIUS);
}

static u32 assist_points(const struct z72_af_display_rect *rect,u32 count,const short *viewport,
                         struct z72_af_display_rect *out)
{
    u32 radius=__atomic_load_n(&active_radius,__ATOMIC_ACQUIRE);
    if (!radius || WORD(MOVIE_STATE) ||
        viewport[0]>=viewport[2] || viewport[1]>=viewport[3]) return 0;
    out[0]=rect[0];
    u32 n=1;
    for (u32 i=1;i<count;++i) {
        const struct z72_af_display_rect *p=&rect[i];
        int x=dot_origin(rect->x,rect->width,p->x,p->width,radius);
        int y=dot_origin(rect->y,rect->height,p->y,p->height,radius);
        if (x<viewport[0] || y<viewport[1] || x+p->width>viewport[2] || y+p->height>viewport[3]) continue;
        out[n]=*p;
        out[n].x=x;
        out[n++].y=y;
    }
    if (radius==MEDIUM_RADIUS) __atomic_fetch_add(&medium_display_frames,1u,__ATOMIC_RELAXED);
    return n;
}

static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_DYNAMIC_M,.base_row=DYNAMIC_ROW,.available=available,.selected=selected_medium,
     .select=select_medium,.leave=leave,.backing_row=backing_row,.base_selected=selected_small,
     .assist_points=assist_points},
    {.target=Z72_AF_DYNAMIC_L,.base_row=DYNAMIC_ROW,.available=available,.selected=selected_large,
     .select=select_large,.leave=leave,.backing_row=backing_row,.assist_points=assist_points},
    {0}
};

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Dynamic-area AF (S)",u"Dynamic-area AF (M)",u"Dynamic-area AF (L)"},
        {u"动态区域 AF (S)",u"动态区域 AF (M)",u"动态区域 AF (L)"},
        {u"動態區域 AF (S)",u"動態區域 AF (M)",u"動態區域 AF (L)"}
    };
    return labels[language][offset];
}

static void bind(u32 first,u32 icon)
{
    areas[0].base_label=first;
    areas[0].label=first+1;
    areas[0].base_icon=icon;
    areas[0].base_outline=icon+1;
    areas[0].icon=icon+2;
    areas[0].outline=icon+3;
    areas[1].label=first+2;
    areas[1].icon=icon+4;
    areas[1].outline=icon+5;
}

static const struct z72_icon_resource images[]={
    {0x100,sizeof(dynamic_small_foreground),{0,0},dynamic_small_foreground},
    {0x100,sizeof(dynamic_small_outline),{0,0},dynamic_small_outline},
    {0x100,sizeof(dynamic_medium_foreground),{0,0},dynamic_medium_foreground},
    {0x100,sizeof(dynamic_medium_outline),{0,0},dynamic_medium_outline},
    {0x100,sizeof(dynamic_large_foreground),{0,0},dynamic_large_foreground},
    {0x100,sizeof(dynamic_large_outline),{0,0},dynamic_large_outline}
};
static const struct z72_menu_resources resources={.labels=3,.icons=6,.label=label,.images=images,.bind=bind};

static void collect(struct z72_diagnostic_log *log)
{
    u32 radius=__atomic_load_n(&active_radius,__ATOMIC_ACQUIRE);
    z72_diagnostics_u32(log,"medium_selected",radius==MEDIUM_RADIUS);
    z72_diagnostics_u32(log,"large_selected",radius==LARGE_RADIUS);
    z72_diagnostics_u32(log,"prepare_hook",__atomic_load_n(&prepare_status,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"select_hook",__atomic_load_n(&select_status,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"medium_prepare_frames",__atomic_load_n(&medium_prepare_frames,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"medium_select_frames",__atomic_load_n(&medium_select_frames,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"medium_display_frames",__atomic_load_n(&medium_display_frames,__ATOMIC_RELAXED));
}

static const struct z72_diagnostics_source diagnostics={"dynamic_area_af",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_dynamic_area_af={
    .prepare_hooks=prepare,.install_hooks=install,.update_live=update,
    .resources=&resources,.photo_af=areas,.diagnostics=&diagnostics
};
