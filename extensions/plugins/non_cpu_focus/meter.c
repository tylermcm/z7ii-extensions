/* SPDX-License-Identifier: MIT */
#include "focus_assist.h"
#include "live_frame.h"
#include "display_state.h"
#include "af_mode.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(const volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    BAR_WIDTH=136, BAR_HEIGHT=12, ARROW_MARGIN=24,
    METER_GUIDE=1u<<8, METER_DIRECTION_SHIFT=9,
    HUD_DIRECTION_SHIFT=8, HUD_BADGE_SHIFT=10,
    BADGE_ROWS=15, BADGE_SIZE=2*BADGE_ROWS+4, BADGE_GAP=4,
    LIVE_POOL=0xb202ce20u, OBJECT_ID=0x2f54u, SAMPLE_MS=64, STALE_MS=300
};
enum { HUD_BAR, HUD_GUIDE, HUD_COUNT };

struct display {
    u32 output,route,frame_root,root,slot;
    u32 width,height,canvas_width,canvas_height,bar_top,guide_x,guide_y;
};
static const struct display displays[]={
    {Z72_LCD_OUTPUT,0,0xb1d697dcu,0xb202ce28u,1183,1024,682,720,480,64,24,24},
    {Z72_EVF_OUTPUT,2,0xb1d6ad3cu,0xb202cfb8u,1181,1280,960,1280,960,128,30,34}
};

struct box { u32 left, top, right, bottom; };
struct view {
    const unsigned char *y;
    u32 pitch, width, height, left, top;
    struct box viewport;
};

/* Each display consumer publishes its own samples for the GUI. */
struct meter {
    u32 publication,published_session,published_time,published_meter;
    u32 last_session,last_sample,smooth,peak;
    struct box last_area;
};
static struct meter meters[2];
/* Settings and the lens property are updated on the GUI task. The preview
 * and AF workers use the published session to discard samples from before
 * a setting or lens change. */
static u32 enabled=1,active_session,generation,session_output,session_bank;
static u32 rangefinder_enabled=1,centered_session,centered_at;
static u32 lens_type,last_lens_poll;
static int lens_checked;
static enum z72_inline_result frame_hook,phase_hook,rangefinder_hook;
static u32 objects[2][HUD_COUNT],painted_badge[2],gui_depth,original_tick,last_repaint,output_before,last_output;

int mf_assist_enabled(void) { return enabled!=0; }

void mf_assist_set_enabled(u32 value)
{
    if (value==enabled) return;
    enabled=value;
    lens_checked=0;
    __atomic_store_n(&active_session,0,__ATOMIC_RELEASE);
}

u32 mf_session(void)
{
    u32 token=__atomic_load_n(&active_session,__ATOMIC_ACQUIRE);
    return (token&1u)==z72_af_selector() ? token : 0;
}

int mf_rangefinder_enabled(void) { return __atomic_load_n(&rangefinder_enabled,__ATOMIC_ACQUIRE)!=0; }

void mf_rangefinder_set_enabled(u32 value)
{
    if (value==(u32)mf_rangefinder_enabled()) return;
    __atomic_store_n(&active_session,0,__ATOMIC_RELEASE);
    __atomic_store_n(&rangefinder_enabled,value,__ATOMIC_RELEASE);
    lens_checked=0;
}

u32 mf_range_session(u32 time)
{
    u32 token=mf_session();
    if (!token || !mf_rangefinder_enabled() ||
        __atomic_load_n(&centered_session,__ATOMIC_ACQUIRE)!=token ||
        time-__atomic_load_n(&centered_at,__ATOMIC_RELAXED)>2u*SAMPLE_MS ||
        __atomic_load_n(&centered_session,__ATOMIC_ACQUIRE)!=token || mf_session()!=token) return 0;
    return token;
}

static u32 now(void) { return CALL(0x1062e59du,u32,void)(); }

static int ram(u32 addr,u32 size)
{
    return !(addr&3u) && addr>=0xb1800000u && addr<=0xb5f00000u-size;
}

static u32 focus_output(void)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),op=BYTE(0xb202be70u);
    if ((op!=0 && op!=2 && op!=5) || WORD(0xb202f728u)!=0xb1821b1cu || WORD(0xb181dabcu) ||
        BYTE(0xb1821b18u) || !z72_live_display_state(z72_af_selector()) || (menu>=1 && menu<=3) ||
        (playback>=1 && playback<=3) || z72_photo_powering_off()) return 0;
    u32 output=z72_active_live_output();
    if ((WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)!=output || BYTE(0xb180854cu)!=(output==Z72_EVF_OUTPUT)) return 0;
    return output;
}

/* Same descriptor pool, crop and CPU addresses as the screenshot module. */
static int describe_frame(u32 root,u32 frame,struct view *view)
{
    if (frame<root+0xf8u || frame>=root+0x538u ||
        (frame-root-0xf8u)%0x88u || HALF(frame+4u)!=2) return 0;
    u32 type=WORD(frame);
    if (type>1) return 0;
    u32 y=WORD(frame+(type ? 0x18u : 0x20u)),pitch=HALF(frame+6u),rows=HALF(frame+0xcu);
    u32 width=HALF(frame+(type ? 0xeu : 0xau)),height=type ? HALF(frame+0x10u) : rows;
    u32 left=type ? HALF(frame+0x12u) : 0,top=type ? HALF(frame+0x14u) : 0;
    struct box viewport={HALF(frame+0x70u),HALF(frame+0x72u),HALF(frame+0x74u),HALF(frame+0x76u)};
    if (!pitch || pitch>4096 || !rows || rows>4096 || width<8 || height<8 ||
        left+width>pitch || top+height>rows || viewport.left>=viewport.right ||
        viewport.top>=viewport.bottom || viewport.right>8192 || viewport.bottom>8192 ||
        y<0x40000000u || y>0xffffffffu-pitch*rows) return 0;
    for (u32 page=y>>20;page<=(y+pitch*rows-1u)>>20;++page) {
        u32 entry=WORD(0xb2b74000u+4u*page)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    *view=(struct view){(const unsigned char *)y,pitch,width,height,left,top,viewport};
    return 1;
}

static struct box guide_area(const struct display *d)
{
    u32 x=d->width/2u,y=d->height/2u;
    return (struct box){x-d->guide_x,y-d->guide_y,x+d->guide_x,y+d->guide_y};
}

/* The hardware rectangle layer is independent of the preview pixels. Its single
 * enabled rectangle identifies the visible point, including off-center points. */
static int focus_area(const struct display *d,struct box *box,u32 *guide)
{
    u32 driver=WORD(0xb180856cu);
    if ((driver!=0xb1801250u && driver!=0xb180126cu) ||
        BYTE(0xb180854cu)!=(d->output==Z72_EVF_OUTPUT)) return 0;
    u32 offset=WORD(driver+4u);
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0)) return 0;
    u32 bank=0x20140000u+offset;
    u32 low=WORD(bank+0x1c00u),high=WORD(bank+0x1c04u)&0x3ffu;
    if ((low&(low-1u)) || (high&(high-1u)) || (low && high)) return 0;
    *guide=!(low|high);
    if (*guide) {
        if (low!=WORD(bank+0x1c00u) || high!=(WORD(bank+0x1c04u)&0x3ffu)) return 0;
        *box=guide_area(d);
        return 1;
    }
    u32 slot=low ? (u32)__builtin_ctz(low) : 32u+(u32)__builtin_ctz(high);
    u32 reg=bank+4u*slot;
    u32 pos=WORD(reg+0x1800u),size=WORD(reg+0x1900u),lines=WORD(reg+0x1a00u);
    if (low!=WORD(bank+0x1c00u) || high!=(WORD(bank+0x1c04u)&0x3ffu) ||
        pos!=WORD(reg+0x1800u) || size!=WORD(reg+0x1900u) || lines!=WORD(reg+0x1a00u)) return 0;
    u32 x=pos&0xffffu,y=(pos>>16)&0x3fffu,w=size&0xffffu,h=(size>>16)&0x3fffu;
    u32 inset_x=((lines>>16)&63u)+1u,inset_y=(lines&63u)+1u;
    if (w<=2u*inset_x || h<=2u*inset_y || x+w>d->width || y+h>d->height) return 0;
    *box=(struct box){x+inset_x,y+inset_y,x+w-inset_x,y+h-inset_y};
    return 1;
}

static unsigned magnitude(int value) { return value<0 ? -value : value; }

static __attribute__((target("hwdiv"))) int measure(const struct display *d,const struct view *view,
                                                    const struct box *box,u32 *score)
{
    /* Normalize the hardware point from panel space into the same viewport
     * used to place this source. Only sample the interior of the mapped box. */
    const struct box *vp=&view->viewport;
    u32 left=box->left*vp->right/d->width,right=box->right*vp->right/d->width;
    u32 top=box->top*vp->bottom/d->height,bottom=box->bottom*vp->bottom/d->height;
    if (left<vp->left || top<vp->top || left>=right || top>=bottom) return 0;
    u32 dx=vp->right-vp->left,dy=vp->bottom-vp->top;
    left=view->left+((left-vp->left)*view->width+dx-1u)/dx;
    right=view->left+(right-vp->left)*view->width/dx;
    top=view->top+((top-vp->top)*view->height+dy-1u)/dy;
    bottom=view->top+(bottom-vp->top)*view->height/dy;
    if (right<=left+4u || bottom<=top+4u) return 0;

    /* Bounded spatial sampling. The two centered luma gradients use only
     * adjacent pixels and remain inside the box at every point. */
    u32 step_x=1u+(right-left-1u)/24u,step_y=1u+(bottom-top-1u)/24u;
    u32 sum=0,count=0;
    for (u32 y=top+1u;y+1u<bottom;y+=step_y) {
        const unsigned char *above=view->y+(y-1u)*view->pitch;
        const unsigned char *row=above+view->pitch,*below=row+view->pitch;
        for (u32 x=left+1u;x+1u<right;x+=step_x) {
            unsigned gx=magnitude((int)row[x+1u]-row[x-1u]);
            unsigned gy=magnitude((int)below[x]-above[x]);
            sum+=gx*gx+gy*gy;
            ++count;
        }
    }
    *score=(sum*8u+count/2u)/count;
    return 1;
}

static void publish(struct meter *m,u32 token,u32 time,u32 value)
{
    u32 n=__atomic_add_fetch(&m->publication,1,__ATOMIC_ACQ_REL);
    __atomic_store_n(&m->published_session,token,__ATOMIC_RELAXED);
    __atomic_store_n(&m->published_time,time,__ATOMIC_RELAXED);
    __atomic_store_n(&m->published_meter,value,__ATOMIC_RELAXED);
    __atomic_store_n(&m->publication,n+1u,__ATOMIC_RELEASE);
}

static __attribute__((target("hwdiv"))) void sample(const struct display *d,struct meter *m,u32 frame,u32 token)
{
    u32 time=now();
    if (token==m->last_session && time-m->last_sample<SAMPLE_MS) return;
    struct box area;
    struct view view;
    u32 guide,score;
    if (!describe_frame(d->frame_root,frame,&view) || !focus_area(d,&area,&guide) ||
        focus_output()!=d->output || mf_session()!=token) {
        u32 expected=token;
        __atomic_compare_exchange_n(&centered_session,&expected,0,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
        return;
    }

    /* The phase measurement was calibrated with a single centered point. */
    int centered=magnitude((int)(area.left+area.right)-(int)d->width)<=2u*d->guide_x &&
                 magnitude((int)(area.top+area.bottom)-(int)d->height)<=2u*d->guide_y;
    if (centered) __atomic_store_n(&centered_at,time,__ATOMIC_RELAXED);
    __atomic_store_n(&centered_session,centered ? token : 0,__ATOMIC_RELEASE);
    if (!measure(d,&view,&area,&score) || focus_output()!=d->output || mf_session()!=token) return;

    if (token!=m->last_session || area.left!=m->last_area.left || area.top!=m->last_area.top ||
        area.right!=m->last_area.right || area.bottom!=m->last_area.bottom) {
        m->smooth=m->peak=score;
    } else {
        /* Avoid blending across a gap, but keep the scale for this measurement box. */
        m->smooth=time-m->last_sample>STALE_MS ? score : (m->smooth+score+1u)/2u;
        if (m->smooth>m->peak) m->peak=m->smooth;
    }
    m->last_session=token;
    m->last_area=area;
    m->last_sample=time;
    u32 fill=m->peak ? (m->smooth*BAR_WIDTH+m->peak/2u)/m->peak : 0;
    enum mf_direction direction=centered ? mf_phase_direction(token,time) : MF_DIRECTION_NONE;
    publish(m,token,time,fill|(guide ? METER_GUIDE : 0)|(direction<<METER_DIRECTION_SHIFT));
}

void mf_observe_frame(u32 route,u32 frame)
{
    u32 token=mf_session();
    if (!token) return;
    u32 index=route==2u;
    const struct display *d=&displays[index];
    if (route==d->route && focus_output()==d->output) sample(d,&meters[index],frame,token);
}

static void rectangle(u32 *rect,u32 left_top,u32 right_bottom,u32 color)
{
    rect[4]=left_top;
    rect[5]=right_bottom;
    rect[14]=color;
    CALL(0x106eefb3u,void,u32 *)(rect);
}

static void paint_arrow(u32 *rect,u32 bar_left,u32 top,enum mf_direction direction)
{
    const u32 ink=0xffd386ffu;
    int farther=direction==MF_DIRECTION_FARTHER;
    u32 left=farther ? bar_left+BAR_WIDTH+6u : bar_left-ARROW_MARGIN;
    u32 tip=farther ? left+16u : left+4u;
    rectangle(rect,left|(top<<16),(left+20u)|((top+BAR_HEIGHT)<<16),0x101010d8u);
    u32 shaft=farther ? left+4u : tip+6u;
    rectangle(rect,shaft|((top+5u)<<16),(shaft+7u)|((top+8u)<<16),ink);
    for (u32 row=0;row<=10u;++row) {
        u32 distance=magnitude((int)row-5),y=top+1u+row;
        u32 a=farther ? tip-5u : tip+distance;
        u32 b=farther ? tip+1u-distance : tip+6u;
        rectangle(rect,a|(y<<16),b|((y+1u)<<16),ink);
    }
}

static void paint_badge(u32 *rect,u32 left,u32 top,u32 badge)
{
    /* One bit per pixel, left to right. The opposing circular arrows end
     * on the left for N and on the right for R. */
    static const unsigned short masks[2][BADGE_ROWS]={
        {0x03e0,0x0c18,0x1004,0x2004,0x2224,0x4264,0x4264,0x42a4,
         0x432f,0x232e,0x2224,0x1000,0x0800,0x0600,0x01e0},
        {0x03e0,0x0c18,0x1004,0x1002,0x11e2,0x1221,0x1221,0x11e1,
         0x78a1,0x3922,0x1222,0x0004,0x0008,0x0030,0x03c0}
    };
    rectangle(rect,left|(top<<16),(left+BADGE_SIZE)|((top+BADGE_SIZE)<<16),badge ? 0x101010d8u : 0);
    if (!badge) return;
    for (u32 row=0;row<BADGE_ROWS;++row) {
        u32 bits=masks[badge-1u][row],y=top+2u+2u*row;
        while (bits) {
            u32 first=__builtin_ctz(bits),end=first+__builtin_ctz(~(bits>>first));
            rectangle(rect,(left+2u+2u*first)|(y<<16),(left+2u+2u*end)|((y+2u)<<16),0xffd386ffu);
            bits&=~((1u<<end)-1u);
        }
    }
}

static void paint_meter(u32 object)
{
    if (!WORD(object+0x44u)) return;
    u32 rect[24];
    for (u32 i=0;i<24;++i) rect[i]=WORD(object+4u*i);
    u32 tl=rect[4],br=rect[5],visible=rect[10];
    rect[10]=1;
    if ((rect[0]-OBJECT_ID)%HUD_COUNT==HUD_BAR) {
        u32 left=(tl&0xffffu)+ARROW_MARGIN,top=tl>>16;
        u32 panel=(rect[0]-OBJECT_ID)/HUD_COUNT,badge=visible ? rect[2]>>HUD_BADGE_SHIFT : 0;
        rectangle(rect,tl,(br&0xffffu)|((top+BAR_HEIGHT)<<16),0);
        if (badge || painted_badge[panel])
            paint_badge(rect,left+(BAR_WIDTH+2u-BADGE_SIZE)/2u,top+BAR_HEIGHT+BADGE_GAP,badge);
        painted_badge[panel]=badge;
        if (!visible) return;
        rectangle(rect,left|(top<<16),(left+BAR_WIDTH+2u)|((top+BAR_HEIGHT)<<16),0x101010d8u);
        u32 fill=rect[2]&255u;
        if (fill && fill<=BAR_WIDTH) rectangle(rect,(left+1u)|((top+1u)<<16),
            (left+1u+fill)|((top+BAR_HEIGHT-1u)<<16),0x54dedcffu);
        enum mf_direction direction=(rect[2]>>HUD_DIRECTION_SHIFT)&3u;
        if (direction!=MF_DIRECTION_NONE) paint_arrow(rect,left,top,direction);
    } else {
        const u32 color=visible ? 0x54dedcffu : 0;
        rectangle(rect,tl, (tl&0xffff0000u)+(br&0xffffu)+0x20000u,color);
        rectangle(rect,(br&0xffff0000u)-0x20000u+(tl&0xffffu),br,color);
        rectangle(rect,tl,(br&0xffff0000u)+(tl&0xffffu)+2u,color);
        rectangle(rect,(tl&0xffff0000u)+(br&0xffffu)-2u,br,color);
    }
}

static __attribute__((target("hwdiv"))) u32 update_object(u32 pool,u32 slots,u32 panel,u32 index,
                                                         int visible,u32 value,int repaint)
{
    const struct display *d=&displays[panel];
    u32 slot=d->slot+index,object=WORD(slots+4u*slot),id=OBJECT_ID+panel*HUD_COUNT+index;
    if (object && (object!=objects[panel][index] || !ram(object,0x140u) ||
                   WORD(object)!=id || WORD(object+0x48u)!=d->root ||
                   WORD(object+0x4cu)!=(u32)paint_meter)) return 0;
    if (!object && visible) {
        object=CALL(0x10634623u,u32,u32,u32,u32)(pool,0,slot);
        if (!object) return 0;
        objects[panel][index]=object;
        WORD(object)=id;
        *(volatile unsigned short *)(object+4u)=6;
        WORD(object+8u)=0;
        WORD(object+0xcu)=6;
        u32 x=(d->canvas_width-BAR_WIDTH-2u)/2u,y=d->bar_top;
        u32 tl=(x-ARROW_MARGIN)|(y<<16);
        u32 br=(x+BAR_WIDTH+2u+ARROW_MARGIN)|((y+BAR_HEIGHT+BADGE_GAP+BADGE_SIZE)<<16);
        if (index==HUD_GUIDE) {
            struct box box=guide_area(d);
            tl=(box.left*d->canvas_width/d->width)|((box.top*d->canvas_height/d->height)<<16);
            br=((box.right*d->canvas_width+d->width-1u)/d->width)|
                (((box.bottom*d->canvas_height+d->height-1u)/d->height)<<16);
        }
        WORD(object+0x98u)=WORD(object+0x10u)=tl;
        WORD(object+0x9cu)=WORD(object+0x14u)=br;
        WORD(object+0x28u)=0;
        WORD(object+0x2cu)=1;
        WORD(object+0x34u)=WORD(object+0x3cu)=2;
        WORD(object+0x38u)=WORD(object+0x40u)=0;
        WORD(object+0x48u)=d->root;
        CALL(0x106ef00bu,void,u32,u32)(object,d->root);
        CALL(0x10739a7du,void,u32,u32)(object,(u32)paint_meter);
        CALL(0x10635cebu,void,u32,u32)(d->root,object);
    }
    if (!object) return 0;
    if (!!WORD(object+0x28u)!=!!visible) CALL(0x106361b7u,void,u32,u32)(object,visible);
    if (visible && (WORD(object+8u)!=value || repaint)) {
        WORD(object+8u)=value;
        CALL(0x1063618bu,void,u32,u32)(object,1);
        CALL(0x1063618bu,void,u32,u32)(d->root,1);
    }
    return WORD(object+0x44u);
}

static void update_hud(u32 output,u32 live,u32 clock,int repaint)
{
    if (output!=output_before || (output!=Z72_LCD_OUTPUT && output!=Z72_EVF_OUTPUT) ||
        BYTE(0xb180854cu)!=(output==Z72_EVF_OUTPUT) ||
        z72_photo_powering_off() || z72_display_work_pending() || !CALL(0x1052336bu,u32,void)()) return;
    u32 panel=output==Z72_EVF_OUTPUT;
    const struct display *d=&displays[panel];
    const struct meter *m=&meters[panel];
    u32 end=d->slot+HUD_COUNT;
    u32 pool=WORD(LIVE_POOL);
    if (!ram(pool,12) || HALF(pool+4u)<end) return;
    u32 slots=WORD(pool+8u);
    if (!ram(slots,4u*end)) return;

    u32 active=mf_session();
    int visible=active && live==output;
    repaint=last_output!=output || (repaint && clock-last_repaint>=SAMPLE_MS);
    last_output=output;
    if (repaint) last_repaint=clock;
    u32 value=0;
    if (visible) {
        u32 n=__atomic_load_n(&m->publication,__ATOMIC_ACQUIRE);
        u32 token=__atomic_load_n(&m->published_session,__ATOMIC_RELAXED);
        u32 time=__atomic_load_n(&m->published_time,__ATOMIC_RELAXED);
        u32 data=__atomic_load_n(&m->published_meter,__ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (!(n&1u) && n==__atomic_load_n(&m->publication,__ATOMIC_RELAXED) &&
            token==active && token==mf_session() && (int)(clock-time)<=(int)STALE_MS) value=data;
    }
    u32 direction=value>>METER_DIRECTION_SHIFT;
    if (direction!=MF_DIRECTION_NONE && direction!=mf_phase_direction(active,clock)) direction=MF_DIRECTION_NONE;
    if (direction!=MF_DIRECTION_NONE && mf_ring_option_enabled(MF_RING_REVERSED))
        direction=direction==MF_DIRECTION_FARTHER ? MF_DIRECTION_NEARER : MF_DIRECTION_FARTHER;
    u32 badge=visible ? mf_ring_badge(clock) : 0;
    u32 bar=(value&255u)|(direction<<HUD_DIRECTION_SHIFT)|(badge<<HUD_BADGE_SHIFT);
    u32 dirty=update_object(pool,slots,panel,HUD_BAR,visible,bar,repaint);
    dirty|=update_object(pool,slots,panel,HUD_GUIDE,visible && (value&METER_GUIDE),0,repaint);
    if (dirty && live && !z72_display_work_pending() && CALL(0x1052273fu,u32,void)() &&
        !z72_display_work_pending() && focus_output()==output)
        CALL(0x105218bbu,void,void)();
}

/* The same cadence also bounds retries if another feature is installing a hook. */
static void update_session(u32 output,u32 time)
{
    u32 bank=z72_af_bank();
    if (bank==Z72_AF_SWITCHING) output=0;
    if (output!=session_output || bank!=session_bank) {
        session_bank=bank;
        session_output=output;
        lens_checked=0;
        __atomic_store_n(&active_session,0,__ATOMIC_RELEASE);
    }
    if (!enabled || !output) return;
    if (lens_checked && time-last_lens_poll<SAMPLE_MS) return;
    last_lens_poll=time;
    u32 type=CALL(0x10634177u,u32,u32)(0x2014u);
    if (!lens_checked || type!=lens_type) {
        lens_type=type;
        lens_checked=1;
        __atomic_store_n(&active_session,0,__ATOMIC_RELEASE);
    }
    if (type!=0 && type!=2) return;
    if (frame_hook==Z72_INLINE_BUSY) frame_hook=z72_live_frame_install();
    if (frame_hook!=Z72_INLINE_READY) return;
    if (mf_rangefinder_enabled()) {
        if (phase_hook==Z72_INLINE_BUSY) phase_hook=mf_phase_install();
        if (rangefinder_hook==Z72_INLINE_BUSY) rangefinder_hook=mf_rangefinder_install();
    }
    if (!mf_session()) {
        /* Drop samples immediately when the selector moves, even before
         * the GUI resets the live session on its next pass. */
        generation+=2;
        if (!generation) generation=2;
        __atomic_store_n(&active_session,generation|bank,__ATOMIC_RELEASE);
    }
}

void mf_before_live(void)
{
    if (gui_depth++==0) {
        original_tick=WORD(0xb181dd90u);
        output_before=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    }
}

void mf_after_live(void)
{
    if (gui_depth==1) {
        u32 live=focus_output(),clock=now();
        update_session(live,clock);
        mf_update_shortcut(clock,mf_session()!=0);
        u32 output=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u,panel=output==Z72_EVF_OUTPUT;
        if (mf_session() || objects[panel][HUD_BAR] || objects[panel][HUD_GUIDE])
            update_hud(output,live,now(),original_tick!=WORD(0xb181dd90u));
    }
    --gui_depth;
}
