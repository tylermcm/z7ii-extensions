/* SPDX-License-Identifier: MIT */
#include "f2_menu.h"
#include "host_version.h"
#include "inline_call.h"
#include "movie.h"
#include "../custom_wide_af/movie.h"
#include "subject_af.h"
#include "../digital_teleconverter/live_zoom.h"

typedef z72_u32 u32;
typedef unsigned char byte;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(p,o) (*(const volatile u32 *)((p)+(o)))
#define WRITE(p,o) (*(volatile u32 *)((p)+(o)))
#define HALF(p,o) (*(const volatile int16_t *)((p)+(o)))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)

enum {
    NATIVE_COUNT=50, DRAW_COUNT=42, HISTORY=4, MAX_AGE=180, NEAR_AGE=70,
    AF_OWNER=0xb1888054u, SELECTED_RECORD=0xb26b29f8u,
    LIVE_REQUEST=0xb1fa34e8u, LIVE_DRAW=0xb1fa3dc8u, DISPLAY_SOURCE=0xb181a5bcu,
    MOVIE=0x100u, AREA_MASK=7u, LEFT_ARROW=1u, RIGHT_ARROW=2u, FOCUS_CONTROL=0xb25f0170u,
    DIRECTIONS=Z72_F2_RIGHT_BUTTON-Z72_F2_UP_BUTTON+1u
};

struct region { int16_t x,y,w,h; }; /* AF-space center, width and height. */
struct corners { int16_t left,top,right,bottom; };
struct subject {
    u32 id;
    struct region parent,eye[2];
};
struct frame {
    u32 number,tick,mode,count,selected_id,eye;
    int16_t width,height;
    struct corners first,selected;
    struct subject subjects[NATIVE_COUNT];
};
struct __attribute__((aligned(4))) rectangle { int16_t x,y,w,h; byte color,reserved; uint16_t flags; };
_Static_assert(sizeof(struct rectangle)==12 && _Alignof(struct rectangle)==4,"Native AF rectangle layout");
struct draw_command { u32 stroke; int16_t x,y,w,h; u32 color; };
static struct rectangle wide_rects[DRAW_COUNT];
static struct draw_command wide_commands[DRAW_COUNT];
/* The hardware writer consumes the same list for kind 3 that it uses for
 * Auto-area AF. Kind 7 uses the single rectangle embedded at +0x40. */
static struct {
    u32 kind,reserved[4];
    struct draw_command *commands;
    u32 count;
} wide_draw={.kind=3u|(3u<<8),.commands=wide_commands};
_Static_assert(sizeof(struct draw_command)==16 && __builtin_offsetof(__typeof__(wide_draw),count)==0x18,
               "Native focus command layout");

static struct frame history[HISTORY],display_frame;
static u32 frame_lock,sequence,display_lock;
static u32 enabled,mode_live,tick_live,palette_live;
static const byte *last_theme;
static u32 install_step,install_error,wide_hook,wide_outputs;
static u32 selection_hook,choice_lock;
/* The display lock protects the directional targets and display_frame. */
static struct {
    u32 mask,target[DIRECTIONS];
    int score[DIRECTIONS];
} neighbors;
struct choice_request { u32 mode,tick,source,target; int width,height; };
static struct choice_request choice;

static const struct z72_inline_site publish_site={
    .site=0x10236ddau,.original=0xffbaf126u,.continuation=0xa62cf8c4u,.island=0x100ffd08u
};
static const struct z72_inline_site clip_site={
    .site=0x106b85c4u,.original=0xfb7af024u,.continuation=0xa000f8cdu,.island=0x100ffd10u
};
static const struct z72_inline_site wide_site={
    .site=0x106b8aaau,.original=0xf88ff000u,.continuation=0xf044b108u,.island=0x100ffd18u
};
static const struct z72_inline_site selection_site={
    .site=0x102307d6u,.original=0xfab1f12eu,.continuation=0x98064601u,.island=0x100ffd20u
};

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }

static int16_t divide(int numerator,int denominator)
{
    int quotient;
    __asm__(".arch_extension idiv\n\tsdiv %0,%1,%2" : "=r"(quotient) : "r"(numerator),"r"(denominator));
    return quotient;
}

static struct region read_region(const byte *data)
{
    return (struct region){HALF(data,0),HALF(data,2),HALF(data,4),HALF(data,6)};
}

static struct corners read_corners(const byte *data)
{
    return (struct corners){HALF(data,0),HALF(data,2),HALF(data,4),HALF(data,6)};
}

static int same_corners(struct corners a,struct corners b)
{
    return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
}

static int valid_region(struct region a,int width,int height)
{
    return a.x>=0 && a.y>=0 && a.x<width && a.y<height &&
        a.w>0 && a.h>0 && a.w<=width && a.h<=height;
}

static int same_position(struct region a,struct region b)
{
    return a.x==b.x && a.y==b.y;
}

static void add_subject(struct frame *frame,const byte *record)
{
    if (record[4]<1u || record[4]>3u) return;
    struct region parent=read_region(record+6);
    if (!valid_region(parent,frame->width,frame->height)) return;

    u32 id=WORD(record,0),i=0;
    for (;i<frame->count;++i) if (frame->subjects[i].id==id) break;
    struct subject *subject=&frame->subjects[i];
    if (i==frame->count) {
        if (i==NATIVE_COUNT) return;
        *subject=(struct subject){.id=id,.parent=parent};
        ++frame->count;
    }
    for (u32 side=0;side<2u;++side) {
        struct region eye=read_region(record+0x2c+10u*side);
        if (!subject->eye[side].w && valid_region(eye,frame->width,frame->height) &&
            eye.w<=parent.w && eye.h<=parent.h &&
            2*__builtin_abs(eye.x-parent.x)<=parent.w+eye.w &&
            2*__builtin_abs(eye.y-parent.y)<=parent.h+eye.h &&
            (!subject->eye[1u-side].w || !same_position(eye,subject->eye[1u-side])))
            subject->eye[side]=eye;
    }
}

static const struct subject *selected_subject(const struct frame *frame)
{
    for (u32 i=0;i<frame->count;++i)
        if (frame->subjects[i].id==frame->selected_id) return &frame->subjects[i];
    return 0;
}

/* Sample the AF records upstream of Nikon's single-rectangle publication.
 * This path performs only bounded reads and writes in module memory. */
static void publish(const byte *result,const u32 *timestamp)
{
    u32 mode=LOAD(mode_live);
    if (mode && result[0x2a]==(mode&AREA_MASK)) {
        const byte *control=result-0x14;
        if (!__atomic_exchange_n(&frame_lock,1u,__ATOMIC_ACQUIRE)) {
            struct frame *frame=&history[sequence++%HISTORY];
            const byte *input=(const byte *)timestamp-0x2c80;
            frame->number=WORD(input,0xac);
            frame->tick=LOAD(tick_live);
            frame->mode=mode;
            frame->selected_id=WORD(control,8);
            /* State 3 replaces the first display rectangle at 0x10236d18.
             * State 4 instead populates the single-rectangle field. */
            frame->first=WORD(result,0x34) ? read_corners(result+0x42) : (struct corners){0};
            frame->selected=control[0x10]==4u ? read_corners(result+0x2ca) : (struct corners){0};
            frame->count=0;
            frame->width=HALF(control,0x52);
            frame->height=HALF(control,0x54);
            frame->eye=0;
            u32 owner=WORD(AF_OWNER,0x18);
            if (owner>=0xb1800000u && owner<0xc0000000u-0x68u && !(owner&3u)) {
                int w=HALF(owner,0xa),h=HALF(owner,0xc);
                if (w>32 && w<=8256 && h>32 && h<=8256) {
                    frame->width=w;
                    frame->height=h;
                }
                frame->eye=WORD(owner,0x64);
            }
            if (frame->width>32 && frame->width<=8256 && frame->height>32 && frame->height<=8256) {
                const byte *table=control+0x12c0;
                u32 n=WORD(table,0xc);
                if (n<=NATIVE_COUNT && WORD(table,0x10)==frame->selected_id)
                    for (u32 i=0;i<n;++i) add_subject(frame,table+0x10+0x40*i);
                const byte *selected=(const byte *)SELECTED_RECORD;
                if (WORD(selected,0)==frame->selected_id) add_subject(frame,selected);
                table=control+0x630;
                n=WORD(table,0xc);
                if (n<=NATIVE_COUNT) {
                    for (u32 i=0;i<n;++i) {
                        const byte *record=table+0x10+0x40*i;
                        add_subject(frame,record);
                        if (control[0x10]==3u && WORD(record,0)==frame->selected_id &&
                            WORD(record,0x28)>=1u && WORD(record,0x28)<=2u)
                            frame->eye=WORD(record,0x28);
                    }
                }
            }
            STORE(frame_lock,0);
        }
    }
    CALL(0x1035dd53u,void,const byte *,const u32 *)(result,timestamp);
}

static int take_frame(const byte *packet)
{
    struct corners box=read_corners(packet+0xc0);
    if (box.left>=box.right || box.top>=box.bottom) return 0;
    if (__atomic_exchange_n(&frame_lock,1u,__ATOMIC_ACQUIRE)) return 0;
    const struct frame *exact=0,*near=0;
    int ambiguous=0;
    u32 number=WORD(packet,0),now=LOAD(tick_live),mode=LOAD(mode_live);
    for (u32 i=0;i<HISTORY && i<sequence;++i) {
        const struct frame *frame=&history[(sequence-i-1u)%HISTORY];
        if (frame->mode!=mode || now-frame->tick>MAX_AGE || !frame->count ||
            (!same_corners(frame->first,box) && !same_corners(frame->selected,box))) continue;
        if (frame->number==number) {
            exact=frame;
            break;
        }
        /* The stock display queue can use the nearest AF report rather than
         * the same video frame. Require the actual stock rectangle too. */
        if (now-frame->tick<=NEAR_AGE) {
            if (!near) near=frame;
            else if (near->selected_id!=frame->selected_id) ambiguous=1;
        }
    }
    const struct frame *chosen=exact ? exact : ambiguous ? 0 : near;
    if (chosen)
        CALL(0x10360f41u,void,void *,const void *,u32)(&display_frame,chosen,sizeof(display_frame));
    STORE(frame_lock,0);
    return chosen!=0;
}

static int project(struct rectangle *box,struct region item,struct region anchor,
                   struct rectangle stock,const struct corners *origin,const struct corners *clip,byte color)
{
    int w=origin->right-origin->left,h=origin->bottom-origin->top;
    int x=stock.x+stock.w/2+divide((item.x-anchor.x)*w,display_frame.width);
    int y=stock.y+stock.h/2+divide((item.y-anchor.y)*h,display_frame.height);
    int bw=divide(item.w*w,display_frame.width),bh=divide(item.h*h,display_frame.height);
    if (bw<8) bw=8;
    if (bh<8) bh=8;
    int l=x-bw/2,r=x+(bw+1)/2,t=y-bh/2,b=y+(bh+1)/2;
    if (l<clip->left) l=clip->left;
    if (t<clip->top) t=clip->top;
    if (r>clip->right) r=clip->right;
    if (b>clip->bottom) b=clip->bottom;
    if (r-l<4 || b-t<4) return 0;
    *box=(struct rectangle){l,t,r-l,b-t,color,0,0};
    return 1;
}

static void arrow_flags(byte *draw,u32 output,u32 left,u32 right)
{
    u32 *arrows=(u32 *)WORD(draw,0x1c);
    if ((u32)arrows!=0xb1fa4f08u) return;
    const uint16_t *sizes=(const uint16_t *)(output==1u ? 0x1092dcbau : 0x1092dcb2u);
    arrows[0]=0;
    arrows[1]=0;
    arrows[2]=left;
    arrows[3]=right;
    arrows[18]=sizes[2];
    arrows[19]=sizes[3];
}

static const byte *match_packet(u32 area)
{
    const byte *packet=(const byte *)WORD(DISPLAY_SOURCE,0);
    if ((packet!=(const byte *)0xb1fa375cu && packet!=(const byte *)0xb1fa4464u) ||
        packet[0x44]!=area || packet[0x61] ||
        (packet[0x400]!=0 && packet[0x400]!=3) || !WORD(packet,0x348) || !take_frame(packet))
        return 0;
    return packet;
}

static int in_area(struct region item,const struct z72_subject_af_roi *roi,int width,int height)
{
    return !roi || z72_subject_af_contains(roi,
        (u32)divide(item.x*Z72_SUBJECT_AF_WIDTH,width),
        (u32)divide(item.y*Z72_SUBJECT_AF_HEIGHT,height));
}

static void add_neighbor(const struct subject *subject,struct region active)
{
    int dx=subject->parent.x-active.x,dy=subject->parent.y-active.y;
    const int along[]={-dy,dy,-dx,dx};
    for (u32 i=0;i<DIRECTIONS;++i) {
        if (along[i]<=0) continue;
        int across=i<2 ? __builtin_abs(dx) : __builtin_abs(dy);
        int score=along[i]+2*across;
        u32 bit=1u<<i;
        if ((neighbors.mask&bit) && score>=neighbors.score[i]) continue;
        neighbors.target[i]=subject->id;
        neighbors.score[i]=score;
        neighbors.mask|=bit;
    }
}

static int switching(u32 mode);

static u32 build_boxes(struct rectangle *rects,struct rectangle stock,const byte *packet,
                       const struct corners *origin,const struct corners *clip,
                       const struct z72_subject_af_roi *roi,u32 *arrows)
{
    const struct subject *selected=selected_subject(&display_frame);
    if (!selected || origin->right<=origin->left || origin->bottom<=origin->top ||
        stock.w<4 || stock.h<4) return 0;
    u32 palette=LOAD(palette_live);
    byte gray=(byte)palette,yellow=(byte)(palette>>8);
    int eye=display_frame.eye>=1u && display_frame.eye<=2u ? (int)display_frame.eye-1 : -1;
    if (eye<0 || !selected->eye[eye].w) {
        int x=(HALF(packet,0xc0)+HALF(packet,0xc4))/2;
        int y=(HALF(packet,0xc2)+HALF(packet,0xc6))/2;
        int distance=0x7fffffff;
        eye=-1;
        for (int i=0;i<2;++i) {
            struct region e=selected->eye[i];
            if (!e.w) continue;
            int score=__builtin_abs(e.x-x)+__builtin_abs(e.y-y);
            if (score<distance) { distance=score; eye=i; }
        }
    }
    struct region anchor=eye<0 ? selected->parent : selected->eye[eye];
    struct rectangle other;
    int width=display_frame.width,height=display_frame.height;
    int second=eye>=0 && selected->eye[1-eye].w && in_area(selected->eye[1-eye],roi,width,height) &&
        project(&other,selected->eye[1-eye],anchor,stock,origin,clip,yellow) &&
        (other.x!=stock.x || other.y!=stock.y);
    u32 total=0;
    u32 limit=DRAW_COUNT-1u-(u32)second;
    for (u32 i=0;i<display_frame.count && total<limit;++i) {
        const struct subject *s=&display_frame.subjects[i];
        if (s==selected) continue;
        u32 before=total;
        for (u32 j=0;j<2u && total<limit;++j)
            if (s->eye[j].w && in_area(s->eye[j],roi,width,height) &&
                project(&rects[total],s->eye[j],anchor,stock,origin,clip,gray)) ++total;
        int eligible=in_area(s->parent,roi,width,height);
        if (total==before && eligible &&
            project(&rects[total],s->parent,anchor,stock,origin,clip,gray)) ++total;
        if (total!=before) {
            if (arrows && s->parent.x!=selected->parent.x)
                *arrows|=s->parent.x<selected->parent.x ? LEFT_ARROW : RIGHT_ARROW;
            if (roi && eligible && switching(display_frame.mode)) add_neighbor(s,selected->parent);
        }
    }
    if (second) rects[total++]=other;
    rects[total++]=stock;
    return total;
}

static u32 expand(struct rectangle *rects,u32 count,const byte *request,byte *draw,u32 output)
{
    const byte *packet=match_packet(Z72_SUBJECT_AF_AUTO);
    if (!packet) return count;
    struct corners clip=read_corners((const byte *)rects+0x1f8);
    struct corners origin=read_corners(request+0x24c);
    clip=(struct corners){clip.left-origin.left,clip.top-origin.top,
                         clip.right-origin.left,clip.bottom-origin.top};
    struct rectangle stock=rects[0];
    if (request[0xa]!=2) stock.color=(byte)(LOAD(palette_live)>>8);
    u32 arrows=0;
    u32 total=build_boxes(rects,stock,packet,&origin,&clip,0,&arrows);
    if (!total) return count;
    /* The stock arrow painter anchors the arrows to the last rectangle. */
    draw[0]=3;
    arrow_flags(draw,output,!!(arrows&LEFT_ARROW),!!(arrows&RIGHT_ARROW));
    return total;
}

static __attribute__((used,noinline)) u32 clip_subject(struct rectangle *rects,u32 count,
                                                       const byte *request,byte *draw,u32 output)
{
    if ((LOAD(mode_live)&AREA_MASK)==Z72_SUBJECT_AF_AUTO && (output==1u || output==4u) && count==1u &&
        (u32)request==LIVE_REQUEST && request[4]>=7u && request[4]<=9u &&
        request[0xb]==1u && request[0xd]!=2u && !request[0x1d0]) {
        if (!__atomic_exchange_n(&display_lock,1u,__ATOMIC_ACQUIRE)) {
            count=expand(rects,count,request,draw,output);
            STORE(display_lock,0);
        }
    }
    return CALL(0x106dccbdu,u32,struct rectangle *,u32)(rects,count);
}

static u32 wide_boxes(const byte *draw,u32 output)
{
    neighbors.mask=0;
    const byte *request=(const byte *)LIVE_REQUEST;
    if ((LOAD(mode_live)&AREA_MASK)!=Z72_SUBJECT_AF_WIDE || draw[0]!=7 ||
        (request[4]!=5 && request[4]!=6) || request[0xd]==2 || request[0x1d0]) return 0;

    struct z72_subject_af_roi roi;
    const byte *packet=match_packet(Z72_SUBJECT_AF_WIDE);
    if (!packet || !z72_subject_af_roi_get(Z72_SUBJECT_AF_WIDE,&roi)) return 0;
    struct corners origin=read_corners(request+0x24c),clip=read_corners(draw+0xa);
    u32 active=WORD(draw,0x4c);
    struct rectangle stock={HALF(draw,0x44),HALF(draw,0x46),HALF(draw,0x48),HALF(draw,0x4a),
        request[0xc]==2 ? (byte)active : (byte)(LOAD(palette_live)>>8),0,0};
    u32 count=build_boxes(wide_rects,stock,packet,&origin,&clip,&roi,0);
    /* Their places are for the whole picture. Switching still works. */
    if (count<2 || tele_zoom_boxes(output)) return 0;
    u32 stroke=(uint16_t)HALF(draw,0x40);
    for (u32 i=0;i<count;++i) {
        const struct rectangle *r=&wide_rects[i];
        wide_commands[i]=(struct draw_command){stroke,r->x,r->y,r->w,r->h,r->color};
    }
    wide_draw.count=count;
    return count;
}

static int switching(u32 mode)
{
    return mode&MOVIE ? movie_boxes_switch() : subject_boxes_switch_enabled();
}

static int consume_direction(u32 button,u32 bank)
{
    u32 mode=LOAD(mode_live);
    if ((mode&(MOVIE|AREA_MASK))!=(bank|Z72_SUBJECT_AF_WIDE) || LOAD(selection_hook)!=Z72_INLINE_READY ||
        !switching(mode)) return 0;
    if (__atomic_exchange_n(&display_lock,1u,__ATOMIC_ACQUIRE)) return 1;

    u32 index=button-Z72_F2_UP_BUTTON,now=LOAD(tick_live);
    if ((neighbors.mask&(1u<<index)) && display_frame.mode==mode && now-display_frame.tick<=MAX_AGE &&
        !__atomic_exchange_n(&choice_lock,1u,__ATOMIC_ACQUIRE)) {
        choice=(struct choice_request){mode,now,display_frame.selected_id,neighbors.target[index],
                                      display_frame.width,display_frame.height};
        STORE(choice_lock,0);
    }
    STORE(display_lock,0);
    return 1;
}

static int photo_direction(u32 button) { return consume_direction(button,0); }
int movie_boxes_direction(u32 button) { return consume_direction(button,MOVIE); }

/* 10230702 already ran its directional searches. The stock branch following
 * the busy check consumes +0x1f74 and the local left result, applying the ID
 * to the actual AF target and handling the native eye-selection state. */
static __attribute__((used,noinline)) u32 allow_selection(u32 control,u32 *stack)
{
    u32 busy=CALL(0x1035ed3du,u32,void)();
    u32 mode=LOAD(mode_live);
    if (busy || control!=FOCUS_CONTROL || (mode&AREA_MASK)!=Z72_SUBJECT_AF_WIDE ||
        *(const volatile byte *)(control+0x1f80u)!=Z72_SUBJECT_AF_WIDE ||
        !switching(mode) || stack[0x18/4] || WORD(control,0x1f74) || WORD(control,0x1f78) ||
        __atomic_exchange_n(&choice_lock,1u,__ATOMIC_ACQUIRE)) return busy;
    struct choice_request pick=choice;
    choice.mode=0;
    STORE(choice_lock,0);
    if (pick.mode!=mode || LOAD(tick_live)-pick.tick>MAX_AGE || WORD(control,8)!=pick.source) return busy;

    struct z72_subject_af_roi roi;
    const byte *table=(const byte *)(control+0x12c0);
    u32 count=WORD(table,0xc);
    if (count>NATIVE_COUNT || !z72_subject_af_roi_get(Z72_SUBJECT_AF_WIDE,&roi)) return busy;
    for (u32 i=0;i<count;++i) {
        const byte *record=table+0x10+0x40*i;
        if (WORD(record,0)!=pick.target || record[4]<1 || record[4]>3) continue;
        struct region parent=read_region(record+6);
        if (!valid_region(parent,pick.width,pick.height) || !in_area(parent,&roi,pick.width,pick.height)) break;
        stack[0x2c/4]=pick.target;
        stack[0xb0/4]=1;
        WRITE(control,0x1f74)=1;
        break;
    }
    return busy;
}

static __attribute__((naked)) void select_hook(void)
{
    __asm__ volatile("mov r0,r4\n mov r1,sp\n b.w allow_selection");
}

/* The native wide-area bitmap and its C1/C2 resize have already run. Only
 * substitute the list for the hardware rectangle submission at this call. */
static u32 submit_wide(u32 output,const byte *draw)
{
    if ((u32)draw!=LIVE_DRAW || (output!=1u && output!=4u) ||
        __atomic_exchange_n(&display_lock,1u,__ATOMIC_ACQUIRE))
        return CALL(0x106b8bcdu,u32,u32,const byte *)(output,draw);
    u32 extended=wide_boxes(draw,output);
    u32 changed=extended || (wide_outputs&output);
    if (changed) {
        CALL(0x106dda49u,void,u32)(output);
        CALL(0x106dda85u,void,u32,const void *)(output,extended ? (const void *)&wide_draw : draw);
        wide_outputs=extended ? wide_outputs|output : wide_outputs&~output;
    }
    STORE(display_lock,0);
    return changed ? 1u : CALL(0x106b8bcdu,u32,u32,const byte *)(output,draw);
}

/* At the stock clipping call the request, command descriptor and display
 * output live in r6, r5 and r10. r0/r1 already carry rectangles and count. */
static __attribute__((naked,noinline)) void clip_hook(void)
{
    __asm__ volatile("mov r2,r6\n"
                     "mov r3,r5\n"
                     "push.w {r10,lr}\n"
                     "bl clip_subject\n"
                     "pop.w {r10,pc}");
}

static void install(void)
{
    if (LOAD(enabled) || LOAD(install_error) || z72_host_detect()!=Z72_HOST_R5) return;
    if (!install_step) {
        enum z72_inline_result rc=z72_inline_call_install(&publish_site,(u32)publish);
        if (rc!=Z72_INLINE_READY) {
            if (rc==Z72_INLINE_MISMATCH) STORE(install_error,1u);
            return;
        }
        install_step=1;
    }
    enum z72_inline_result rc=z72_inline_call_install(&clip_site,(u32)clip_hook);
    if (rc==Z72_INLINE_MISMATCH) STORE(install_error,2u);
    if (rc==Z72_INLINE_READY) STORE(enabled,1u);
}

void movie_boxes_update(void)
{
    install();
    if (!LOAD(enabled)) return;
    if (LOAD(wide_hook)==Z72_INLINE_BUSY)
        STORE(wide_hook,z72_inline_call_install(&wide_site,(u32)submit_wide));
    u32 bank=WORD(0xb25519b8u,0) ? MOVIE : 0;
    if (switching(bank) && LOAD(wide_hook)==Z72_INLINE_READY && LOAD(selection_hook)==Z72_INLINE_BUSY)
        STORE(selection_hook,z72_inline_call_install(&selection_site,(u32)select_hook));
    u32 mode=0;
    u32 area=property(bank ? MOVIE_AF_AREA : Z72_SUBJECT_AF_AREA);
    int wide=area==Z72_SUBJECT_AF_WIDE;
    if ((area==Z72_SUBJECT_AF_AUTO || (wide && LOAD(wide_hook)==Z72_INLINE_READY)) &&
        (bank ? movie_boxes_view() && property(0x168c)==1 && movie_af_focus_supported(property(MOVIE_AF_FOCUS)) :
                z72_f2_photo_view() && z72_subject_af_focus_supported(property(Z72_SUBJECT_AF_FOCUS)))) {
        u32 subject=property(bank ? (wide ? MOVIE_AF_WIDE : MOVIE_AF_AUTO) :
                                   (wide ? Z72_SUBJECT_AF_WIDE_SUBJECT : Z72_SUBJECT_AF_AUTO_SUBJECT));
        /* Never match history, directional picks or eye anchors across banks. */
        if ((!bank && !wide) || subject==1u || subject==2u)
            mode=area|(subject<<3)|bank|(bank && wide ? wide_movie_active()<<9 : 0u);
        STORE(tick_live,z72_subject_af_tick()|1u);
        /* The normal focus palette uses 1..8, the alternate theme 20..27.
         * Find the closest stock neutral color to medium gray. */
        const byte *theme=(const byte *)0x1092dca0u+(property(0x11c2u) ? 9u : 0u);
        if (theme!=last_theme) {
            u32 gray=theme[3],best=0xffffffffu;
            for (u32 i=1;i<=8;++i) {
                u32 index=theme[i];
                const uint16_t *rgb=CALL(0x1046ea43u,const uint16_t *,u32,u32,u32)(index,0,0);
                if (!rgb) break;
                int r=rgb[0]>>8,g=rgb[1]>>8,b=rgb[2]>>8;
                u32 score=4*(__builtin_abs(r-g)+__builtin_abs(g-b))+
                    __builtin_abs(r-153)+__builtin_abs(g-153)+__builtin_abs(b-153);
                if (score<best) { best=score; gray=index; }
            }
            STORE(palette_live,gray|((u32)theme[1]<<8));
            last_theme=theme;
        }
    } else last_theme=0;
    STORE(mode_live,mode);
}

const struct z72_feature z72_subject_boxes={
    .setup=&subject_boxes_menu,.load_settings=subject_boxes_load_settings,.install_hooks=install,
    .consume_photo_direction=photo_direction,.update_live=movie_boxes_update,
    .f2=subject_boxes_directions,.resources=&subject_boxes_resources
};
