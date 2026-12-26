/* SPDX-License-Identifier: MIT */
/* Enlarged live view. A frame is changed just before native code queues it for
 * the display. Two ways: enlarge.c rewrites the picture in its memory, so the
 * display gets a normal frame. Or, as a test, the display gets a smaller part
 * of the frame and its scaler is switched on here, because the camera does not
 * do that: in live view, its magnifier, and playback it shows frames 1:1. */
#include "live_zoom.h"
#include "display_state.h"
#include "enlarge.h"
#include "inline_call.h"
#include "photo_capture_state.h"
#include "teleconverter.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),x,__ATOMIC_RELEASE)

enum {
    SUBMIT=0x102692cbu, HASH_START=2166136261u, HASH_STEP=16777619u, GOOD=1, BAD=2,
    MOVIE=0xb25519b8u, PAGE_TABLE=0xb2b74000u, SECTION=20, UNCACHED=0x14422, CACHED=0x14426,
    NV12=2, SURFACE_WORDS=7, RECT_WORDS=8, HEAP=0xb1800000u, HEAP_END=0xb5f00000u,
    /* Display registers. */
    DRIVER=0xb180856cu, BANK=0x20140000u, SIZE=0x204, PLANE=0x210, PLANE_IN_USE=0x260,
    SCALER=0x400, SCALE_X=0x404, SCALE_Y=0x408, PLACE=0x600,
    RATIO_BITS=0x1f1f, SAME_SIZE=0x101, SIZE_BITS=0x3fffffff,
    MOST_BORDER=48, PROVEN_FRAMES=20, NO_FRAMES_MS=1000, PASS_MS=100,
    /* The time between frames is measured first. Smooth enlarging may take
     * three quarters of it. Plain enlarging may take longer if the camera then
     * hands over fewer frames, but the task always keeps some time to rest. */
    MEASURE=4, LONGEST_GAP_US=100000, SMOOTH_MAX_US=25000, PLAIN_MAX_US=45000,
    SMOOTH_OVER=4, PLAIN_OVER=8
};

/* The calls that hand a finished frame to the display queue, in the two native
 * functions Open Gate also uses. The hashes below cover all of them. */
static const struct { u32 start,bytes,hash; } native_code[]={
    {0x10269566u,0x124u,0xe5acc702u}, {0x10269a6eu,0x2c8u,0xeab9dcd3u}
};
static const struct z72_inline_site sites[ZOOM_SITES]={
    {.site=0x1026961eu,.original=0xfe54f7ffu,.continuation=0,.island=0x100ffcf0u},
    {.site=0x10269666u,.original=0xfe30f7ffu,.continuation=0,.island=0x100ffcf8u},
    {.site=0x10269b82u,.original=0xfba2f7ffu,.continuation=0,.island=0x100ffd00u},
    {.site=0x10269bd4u,.original=0xfb79f7ffu,.continuation=0,.island=0x100ffea8u},
    {.site=0x10269cdcu,.original=0xfaf5f7ffu,.continuation=0,.island=0x100ffed0u}
};
static const unsigned char factors[ZOOM_STEPS]={
    [ZOOM_OFF]=TELE_OFF, [ZOOM_2_0]=TELE_2_0, [ZOOM_1_4]=TELE_1_4,
    [ZOOM_2_0_SCALER]=TELE_2_0, [ZOOM_1_4_SCALER]=TELE_1_4
};

static struct zoom_log state;
static u32 squares,asked;
/* What the GUI task wants on the displays: step | size of the image area<<8,
 * as its number in z72_crop_sources plus one | number of the press<<16.
 * Zero while there is no crop. */
static u32 wanted,presses;
/* Written by the task that submits frames. Others read the plan in use. */
static struct zoom_plan plans[ZOOM_DISPLAYS][2];
static struct enlarge_shape shapes[ZOOM_DISPLAYS][2];
static u32 active[ZOOM_DISPLAYS];   /* One plus the index of the plan in use. */
static u32 made_for[ZOOM_DISPLAYS],made_pitch[ZOOM_DISPLAYS];
static u32 refused[ZOOM_DISPLAYS];  /* Steps that did not work here, as bits. */
/* One frame at a time: from choosing the plan until the picture is enlarged. */
static u32 changing;
/* The latest frames of the scaler steps: where each starts, and its size and
 * place on the screen. A ratio of zero is a normal frame. */
static struct { u32 address,size,place,ratio,native_size,native_place,display; } submitted[8];
static u32 submit_count;
/* Display task only: what this module changed in each of the two register banks. */
static struct { u32 on,ratio,size,place,x,y,native_size,native_place; } forced[2];
#define FORCED(bank) forced[((bank)-BANK)/0x4000u]

const struct zoom_log *tele_zoom_log(void) { return &state; }
u32 tele_zoom_step(void) { return LOAD(state.step); }
u32 tele_zoom_squares(void) { return LOAD(squares) ? LOAD(state.step) : 0; }

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }
static u32 clock_us(void)
{
    unsigned long long time;
    CALL(0x103a30f1u,void,unsigned long long *)(&time);
    return (u32)time;
}
static u32 display_of(u32 output) { return output==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD; }
static int by_scaler(u32 step) { return step>=ZOOM_2_0_SCALER; }
static u32 step_of(u32 want) { return want&255u; }
static int locked(void) { return !__atomic_exchange_n(&changing,1u,__ATOMIC_ACQUIRE); }

/* A new press may try again what was too slow before. Not a step that stopped the frames. */
static void pressed(u32 next,u32 count_squares)
{
    STORE(asked,clock_ms());
    ++state.pressed[next];
    for (u32 d=0;d<ZOOM_DISPLAYS;++d) __atomic_fetch_and(&refused[d],0xffffu,__ATOMIC_ACQ_REL);
    STORE(presses,presses+1u);
    STORE(squares,count_squares);
    STORE(state.step,next);
}

static const struct zoom_plan *current(u32 display)
{
    const u32 index=LOAD(active[display]);
    return index && plans[display][index-1u].ratio ? &plans[display][index-1u] : 0;
}

static int same(const struct zoom_picture *a,const struct zoom_picture *b)
{
    return a->size==b->size && a->corner==b->corner && a->start==b->start && a->end==b->end;
}

void tele_zoom_choose(u32 factor)
{
    pressed(factor==TELE_2_0 ? ZOOM_2_0 : factor==TELE_1_4 ? ZOOM_1_4 : ZOOM_OFF,0);
}

u32 tele_zoom_next(u32 factor)
{
    const u32 before=tele_zoom_squares();
    const u32 next=before && factors[before]==factor ? (before+1u)%ZOOM_STEPS : ZOOM_2_0;
    pressed(next,next!=ZOOM_OFF);
    return factors[next];
}

/* The words at descriptor+0xc..+0x14, which the submit call has at surface+8. */
static struct zoom_picture picture_of(const u32 *surface,const u32 *rect)
{
    return (struct zoom_picture){(surface[2]>>16)|(surface[3]<<16),(surface[3]>>16)|(surface[4]<<16),rect[6],rect[7]};
}

static __attribute__((target("hwdiv"))) int reduced(u32 a,u32 b)
{
    while (b) {
        const u32 rest=a%b;
        a=b;
        b=rest;
    }
    return a==1u;
}

/* The scaler takes a numerator and a denominator up to 31. Show the same as
 * the photo or slightly more, never less than 99.7 percent of it. On the
 * camera the size and place of a target that starts on an odd line were not
 * used, so it always starts on an even one. */
static __attribute__((target("hwdiv"))) int scaler_plan(const struct zoom_picture *native,u32 area,u32 source,
                                                      struct zoom_plan *out)
{
    const u32 width=(u16)native->size,height=native->size>>16;
    const u32 x0=(u16)native->start,y0=native->start>>16,x1=(u16)native->end,y1=native->end>>16;
    struct z72_aspect_crop window;
    if (width<480u || width>1280u || height<240u || height>960u || x1<=x0 || y1<=y0 || x1>1280u || y1>1280u ||
        !z72_aspect_crop(area,(u16)source,source>>16,&window)) return 0;
    const u32 across=x1-x0,down=y1-y0;
    /* Wanted ratio in 1/4096: source*across/(crop*width). */
    const u32 wanted=(u32)(u16)source*across*256u/window.width*16u/width;
    u32 best=~0u;
    for (u32 den=1;den<=31u;++den)
        for (u32 num=den;num<=31u;++num) {
            if (num*4096u*1000u>den*wanted*1003u || num*4096u*100u<den*wanted*95u || !reduced(num,den)) continue;
            const int off=(int)(num*4096u-den*wanted);
            const u32 error=(u32)(off<0 ? -off : off)*8u/(den*wanted/256u)*(across+down)/2048u;
            /* Even sizes that the ratio enlarges without a remainder. */
            const u32 step=den&1u ? 2u*den : den;
            u32 w=across*den/num,h=down*den/num;
            w=(w<width ? w : width)/step*step;
            h=(h<height ? h : height)/step*step;
            if (!h) continue;
            for (;w && across-w/den*num<=MOST_BORDER;w-=step) {
                /* Start on a multiple of 16 pixels, at most 8 away from the middle. */
                const u32 middle=(native->corner&0xffffu)+(width-w)/2u,left=(middle+8u)&~15u;
                const u32 beside=left>middle ? left-middle : middle-left;
                const u32 tw=w/den*num,th=h/den*num,cost=across-tw+down-th+error+4u*beside;
                if (cost>=best || left<(native->corner&0xffffu) || left+w>(native->corner&0xffffu)+width) continue;
                best=cost;
                const u32 top=(native->corner>>16)+(((height-h)/2u)&~1u);
                const u32 tx=x0+(across-tw)/2u,ty=y0+((down-th)/2u&~1u);
                out->shown.size=w|(h<<16);
                out->shown.corner=left|(top<<16);
                out->shown.start=tx|(ty<<16);
                out->shown.end=(tx+tw)|((ty+th)<<16);
                out->ratio=num|(den<<8);
                out->scale=num*4096u/den*width/across;
                /* Where the first corner of the whole picture would be now. */
                out->x=((int)(tx-x0)*(int)den-(int)(left-(native->corner&0xffffu))*(int)num)*ZOOM_UNIT/(int)(den*across);
                out->y=((int)(ty-y0)*(int)den-(int)(top-(native->corner>>16))*(int)num)*ZOOM_UNIT/(int)(den*down);
            }
        }
    if (best==~0u) return 0;
    out->native.size=native->size;
    out->native.corner=native->corner;
    out->native.start=native->start;
    out->native.end=native->end;
    return 1;
}

/* The whole picture stays where it is and shows its middle. */
static __attribute__((target("hwdiv"))) int memory_plan(const struct zoom_picture *native,u32 pitch,u32 area,u32 source,
                                                        struct zoom_plan *out,struct enlarge_shape *shape)
{
    struct z72_aspect_crop window;
    if (!z72_aspect_crop(area,(u16)source,source>>16,&window) ||
        !enlarge_shape(shape,pitch,native->size,native->corner,area==Z72_VIEW_TELE_2_0,
                       window.width|((u32)window.height<<16),source)) return 0;
    out->native.size=out->shown.size=native->size;
    out->native.corner=out->shown.corner=native->corner;
    out->native.start=out->shown.start=native->start;
    out->native.end=out->shown.end=native->end;
    out->ratio=shape->num|(shape->den<<8);
    out->scale=shape->num*ZOOM_UNIT/shape->den;
    out->x=out->y=-(int)((shape->num-shape->den)*(ZOOM_UNIT/2)/shape->den);
    return 1;
}

static u32 area_of(u32 step) { return factors[step]==TELE_2_0 ? Z72_VIEW_TELE_2_0 : Z72_VIEW_TELE_1_4; }

/* Submitting task. A new press, image area or frame shape gets its plan with
 * its first frame, so no frame is ever changed with the plan of another. */
/* Bits for a step that stopped the frames, and 16 bits further one that was too slow. */
static int refuses(u32 d,u32 step) { return (LOAD(refused[d])&(0x10001u<<step))!=0; }

/* Only with `changing` held. */
static const struct zoom_plan *plan_for(u32 d,u32 want,const struct zoom_picture *picture,u32 pitch)
{
    static u32 latest[ZOOM_DISPLAYS];
    const u32 step=step_of(want),index=active[d];
    if (index && made_for[d]==want && made_pitch[d]==pitch &&
        same(picture,&plans[d][index-1u].native)) return current(d);

    const struct z72_crop_source *from=&z72_crop_sources[((want>>8)&255u)-1u];
    const u32 source=from->width|((u32)from->height<<16);
    /* Always the other one: a reader may still use the plan before. */
    const u32 next=latest[d]^=1u;
    struct zoom_plan *plan=&plans[d][next];
    /* A picture with black bars inside the frame would have another shape. */
    const u32 across=(u16)picture->size*from->height,down=(picture->size>>16)*from->width;
    const int good=(across>down ? across-down : down-across)<=down/100u &&
        (by_scaler(step) ? scaler_plan(picture,area_of(step),source,plan) :
                           memory_plan(picture,pitch,area_of(step),source,plan,&shapes[d][next]));
    if (!good) {
        plan->native.size=picture->size;
        plan->native.corner=picture->corner;
        plan->native.start=picture->start;
        plan->native.end=picture->end;
        plan->ratio=0;
    }
    struct zoom_trial *t=&state.trials[d][step-1u];
    struct zoom_trial *longest=&state.longest[d][step-1u];
    const u32 tries=t->tries,keep=t->zoomed>longest->zoomed;
    for (u32 i=0;i<sizeof(*t)/4u;++i) {
        if (keep) ((volatile u32 *)longest)[i]=((const volatile u32 *)t)[i];
        ((volatile u32 *)t)[i]=0;
    }
    t->tries=tries+1u;
    t->ended=good ? ZOOM_RUNNING : ZOOM_NO_RATIO;
    t->asked=LOAD(asked);
    for (u32 i=0;i<sizeof(*plan)/4u;++i) ((volatile u32 *)&t->plan)[i]=((const volatile u32 *)plan)[i];
    made_for[d]=want;
    made_pitch[d]=pitch;
    /* Every press tries the smooth way again. */
    state.views[d].quality=ZOOM_SMOOTH;
    state.views[d].over=0;
    STORE(active[d],next+1u);
    return good ? plan : 0;
}

/* Cached or uncached memory that the processor may read and write, or zero. */
static u32 frame_memory(u32 address,u32 bytes)
{
    if (!bytes || address<0x40000000u || address>0xffffffffu-bytes) return 0;
    u32 kind=0;
    for (u32 page=address>>SECTION;page<=(address+bytes-1u)>>SECTION;++page) {
        const u32 entry=WORD(PAGE_TABLE+4u*page)^(page<<SECTION);
        if ((entry!=UNCACHED && entry!=CACHED) || (kind && entry!=kind)) return 0;
        kind=entry;
    }
    return kind;
}

/* Too slow for a while: enlarge without smoothing, then not at all. `gap` is
 * the time since the frame before. The time on the clock includes other tasks. */
static void judge(u32 d,u32 step,struct zoom_view *view,struct zoom_trial *t,u32 us,u32 gap)
{
    const u32 smooth=view->quality==ZOOM_SMOOTH;
    u32 limit=PLAIN_MAX_US;
    if (smooth) {
        limit=view->interval/4u*3u;
        if (!limit || limit>SMOOTH_MAX_US) limit=SMOOTH_MAX_US;
    }
    if (us<=limit && us<=gap-gap/8u) {
        view->over=0;
        return;
    }
    if (++view->over<(smooth ? SMOOTH_OVER : PLAIN_OVER)) return;
    view->over=0;
    if (smooth) {
        view->quality=ZOOM_PLAIN;
        return;
    }
    /* Other tasks have more to do while a photo is taken and saved. That passes. */
    if (!z72_photo_capture_idle()) return;
    t->ended=ZOOM_TOO_SLOW;
    __atomic_fetch_or(&refused[d],0x10000u<<step,__ATOMIC_ACQ_REL);
}

/* Only with `changing` held. */
static int enlarge(u32 d,u32 step,struct zoom_view *view,struct zoom_trial *t,const u32 *surface,u32 gap)
{
    const u32 pitch=surface[0]>>16,rows=surface[2]&0xffffu,y=surface[5],uv=surface[6];
    const struct enlarge_shape *shape=&shapes[d][active[d]-1u];
    const u32 kind=frame_memory(y,pitch*rows);
    view->memory=WORD(PAGE_TABLE+4u*(y>>SECTION))^(y>>SECTION<<SECTION);
    if (((y|uv)&63u) || uv<y || uv-y<pitch*rows || shape->top+shape->height>rows ||
        !kind || frame_memory(uv,pitch*rows/2u)!=kind) {
        ++t->unsuitable;
        return 0;
    }
    const u32 quality=view->quality,began=clock_us();
    const int fresh=enlarge_frame(shape,y,uv,quality==ZOOM_SMOOTH,kind==CACHED);
    const u32 us=clock_us()-began;
    if (!fresh) {
        ++t->again;
        return 1;
    }
    ++t->work[quality].frames;
    t->work[quality].total+=us;
    if (us>t->work[quality].most) t->work[quality].most=us;
    judge(d,step,view,t,us,gap);
    return 1;
}

/* The display takes a frame from the queue later. This note tells what it was. */
static void note_scaler_frame(u32 d,const u32 *surface,const struct zoom_picture *native,const struct zoom_plan *plan)
{
    const struct zoom_picture *picture=plan ? &plan->shown : native;
    const u32 count=submit_count,slot=count%8u,pitch=surface[0]>>16;
    STORE(submitted[slot].address,0);
    submitted[slot].size=picture->size;
    submitted[slot].place=picture->start;
    submitted[slot].ratio=plan ? plan->ratio : 0;
    submitted[slot].native_size=native->size;
    submitted[slot].native_place=native->start;
    submitted[slot].display=d;
    STORE(submitted[slot].address,surface[5]+(picture->corner>>16)*pitch+(picture->corner&0xffffu));
    STORE(submit_count,count+1u);
}

static u32 frame_submit(u32 route,u32 config,const u32 *rect,const u32 *surface,u32 owner,u32 secondary)
{
    typedef u32 (*submit_fn)(u32,u32,const u32 *,const u32 *,u32,u32);
    const submit_fn native=(submit_fn)SUBMIT;
    const u32 from=(u32)__builtin_return_address(0)&~1u;
    /* Movies use the same calls. They never pass this line changed. */
    if (WORD(MOVIE) || !LOAD(state.step)) return native(route,config,rect,surface,owner,secondary);
    u32 site=0;
    while (site<ZOOM_SITES && from!=sites[site].site+4u) ++site;
    /* As logged on the camera. */
    const u32 d=route<=1u ? ZOOM_LCD : route==4u || route==5u ? ZOOM_EVF : ZOOM_DISPLAYS;
    if (site<ZOOM_SITES) {
        ++state.calls[secondary!=0][site];
        state.routes[site]|=1u<<(route<31u ? route : 31u);
    }
    if (d==ZOOM_DISPLAYS) return native(route,config,rect,surface,owner,secondary);
    struct zoom_view *view=&state.views[d];
    if (secondary) view->second=surface[5];
    if (site==ZOOM_SITES || secondary) return native(route,config,rect,surface,owner,secondary);

    const struct zoom_picture picture=picture_of(surface,rect);
    const u32 now=clock_us(),before=view->last,gap=now-before<LONGEST_GAP_US ? now-before : LONGEST_GAP_US;
    /* One call site hands over the same frame twice, with routes 0 and 1. */
    const int repeated=view->frames && surface[5]==view->surface[5];
    if (view->frames && !view->zoomed && !repeated) {
        if (gap<LONGEST_GAP_US) view->interval=view->interval ? (3u*view->interval+gap)/4u : gap;
        ++view->measured;
    }
    ++view->frames;
    if (!repeated) view->last=now;
    view->outputs=WORD(Z72_ACTIVE_OUTPUT_BITS);
    for (u32 i=0;i<SURFACE_WORDS;++i) view->surface[i]=surface[i];
    view->place[0]=picture.start;
    view->place[1]=picture.end;

    const u32 want=LOAD(wanted),step=step_of(want);
    if (!want) {
        STORE(view->zoomed,0);
        STORE(view->confirmed,0);
        return native(route,config,rect,surface,owner,secondary);
    }
    const struct zoom_plan *plan=0;
    struct zoom_trial *t=&state.trials[d][step-1u];
    struct zoom_picture shown=picture;
    if (view->measured>=MEASURE && !refuses(d,step) && (surface[0]&0xffffu)==NV12 && z72_xpan_photo_live()) {
        if (locked()) {
            plan=plan_for(d,want,&picture,surface[0]>>16);
            if (plan && !by_scaler(step) && !enlarge(d,step,view,t,surface,gap)) plan=0;
            if (by_scaler(step)) note_scaler_frame(d,surface,&picture,plan);
            if (plan) {
                shown.size=plan->shown.size;
                shown.corner=plan->shown.corner;
                shown.start=plan->shown.start;
                shown.end=plan->shown.end;
            }
            STORE(changing,0);
        } else ++t->busy;
    }
    if (!plan) {
        STORE(view->zoomed,0);
        STORE(view->confirmed,0);
        if (t->zoomed) ++t->plain;
        return native(route,config,rect,surface,owner,secondary);
    }
    const u32 ms=clock_ms();
    if (!t->zoomed++) t->first=ms;
    else if (ms-t->last>t->gap) t->gap=ms-t->last;
    if (view->zoomed==step && !by_scaler(step) && !repeated) t->work[view->quality].between+=gap;
    t->last=ms;
    STORE(view->zoomed,step);
    if (!by_scaler(step)) {
        STORE(view->confirmed,step);
        return native(route,config,rect,surface,owner,secondary);
    }

    /* Native code needs seven words. Pass a few more of its own, if they can be read. */
    u32 image[2*SURFACE_WORDS],target[RECT_WORDS];
    const int more=(u32)surface>=HEAP && (u32)surface<=HEAP_END-sizeof(image);
    for (u32 i=0;i<2u*SURFACE_WORDS;++i) image[i]=i<SURFACE_WORDS || more ? surface[i] : 0;
    for (u32 i=0;i<RECT_WORDS;++i) target[i]=rect[i];
    image[2]=(image[2]&0xffffu)|(shown.size<<16);
    image[3]=(shown.size>>16)|(shown.corner<<16);
    image[4]=(image[4]&0xffff0000u)|(shown.corner>>16);
    target[6]=shown.start;
    target[7]=shown.end;
    return native(route,config,target,image,owner,secondary);
}

/* Registers of the display in use, or zero while it is changing or off. */
static u32 register_bank(u32 *display)
{
    const u32 driver=WORD(DRIVER),evf=BYTE(0xb180854cu);
    if ((driver!=0xb1801250u && driver!=0xb180126cu) || evf>1u) return 0;
    const u32 offset=WORD(driver+4u);
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0u)) return 0;
    if (!(WORD(Z72_ACTIVE_OUTPUT_BITS)&(evf ? (u32)Z72_EVF_OUTPUT : (u32)Z72_LCD_OUTPUT))) return 0;
    if ((WORD(BANK+offset+0x1100u)&255u)!=(evf ? 3u : 1u)) return 0;
    *display=evf ? ZOOM_EVF : ZOOM_LCD;
    return BANK+offset;
}

static void change(u32 address,u32 bits,u32 value)
{
    const u32 old=WORD(address),next=(old&~bits)|value;
    if (old!=next) WORD(address)=next;
}

/* Only undo what is still ours. Native code may have set some of these
 * registers since. With a ratio of its own, the scaler is its own, too. */
static void release_scaler(u32 bank)
{
    const u32 ours=FORCED(bank).ratio,x=WORD(bank+SCALE_X)&RATIO_BITS,y=WORD(bank+SCALE_Y)&RATIO_BITS;
    if ((x==ours || x==SAME_SIZE) && (y==ours || y==SAME_SIZE)) {
        if (WORD(bank+SCALER)==1u) WORD(bank+SCALER)=0;
        if (x==ours) WORD(bank+SCALE_X)=FORCED(bank).x;
        if (y==ours) WORD(bank+SCALE_Y)=FORCED(bank).y;
    }
    if ((WORD(bank+SIZE)&SIZE_BITS)==FORCED(bank).size) change(bank+SIZE,SIZE_BITS,FORCED(bank).native_size);
    if ((WORD(bank+PLACE)&SIZE_BITS)==FORCED(bank).place) change(bank+PLACE,SIZE_BITS,FORCED(bank).native_place);
    __asm__ volatile("dsb sy" ::: "memory");
    FORCED(bank).on=0;
}

static void read_registers(u32 bank,u32 out[5])
{
    out[0]=WORD(bank+SIZE);
    out[1]=WORD(bank+SCALER);
    out[2]=WORD(bank+SCALE_X);
    out[3]=WORD(bank+SCALE_Y);
    out[4]=WORD(bank+PLACE);
}

/* Display task, after the native handler. On the camera it always set the
 * address of the next frame, but its size and place only for some frames, and
 * never the scaler. So size, place and scale follow the address here. */
void tele_zoom_after(u32 command,u32 result)
{
    (void)result;
    const u32 step=LOAD(state.step),count=LOAD(submit_count);
    /* A frame of a scaler step can still arrive after the step has ended. */
    if (!count || !zoom_picture_command(command)) return;
    u32 d;
    const u32 bank=register_bank(&d);
    if (!bank || !(WORD(bank+0x110u)&1u)) return;
    const u32 address=WORD(bank+PLANE+4u*((WORD(bank+PLANE_IN_USE)>>16)&3u));
    u32 slot=8;
    for (u32 age=1;address && age<=8u && age<=count && slot==8u;++age)
        if (LOAD(submitted[(count-age)%8u].address)==address && submitted[(count-age)%8u].display==d) slot=(count-age)%8u;
    if (slot==8u || !submitted[slot].ratio) {
        if (FORCED(bank).on) release_scaler(bank);
        return;
    }
    const u32 ratio=submitted[slot].ratio,size=submitted[slot].size,place=submitted[slot].place;
    /* The memory may have been given to a newer frame while this was read. */
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (submitted[slot].address!=address) return;
    struct zoom_trial *t=&state.trials[d][(by_scaler(step) ? step : (u32)ZOOM_2_0_SCALER)-1u];
    u32 now[5];
    read_registers(bank,now);
    if (FORCED(bank).on && (FORCED(bank).ratio!=ratio || FORCED(bank).size!=size)) {
        release_scaler(bank);
        read_registers(bank,now);
    }
    const u32 x=now[2]&RATIO_BITS,y=now[3]&RATIO_BITS;
    if (!FORCED(bank).on) {
        if (now[1] || x!=SAME_SIZE || y!=SAME_SIZE) {
            ++t->foreign;
            return;
        }
        FORCED(bank).x=now[2];
        FORCED(bank).y=now[3];
        FORCED(bank).ratio=ratio;
        FORCED(bank).size=size;
        FORCED(bank).place=place;
        FORCED(bank).native_size=submitted[slot].native_size;
        FORCED(bank).native_place=submitted[slot].native_place;
        FORCED(bank).on=1;
    }
    if (now[1]==1u && x==ratio && y==ratio && (now[0]&SIZE_BITS)==size && (now[4]&SIZE_BITS)==place) {
        ++t->kept;
    } else {
        for (u32 i=0;i<5u;++i) t->before[i]=now[i];
        change(bank+SCALE_X,RATIO_BITS,ratio);
        change(bank+SCALE_Y,RATIO_BITS,ratio);
        change(bank+SIZE,SIZE_BITS,size);
        change(bank+PLACE,SIZE_BITS,place);
        WORD(bank+SCALER)=1;
        __asm__ volatile("dsb sy" ::: "memory");
        read_registers(bank,t->after);
        ++t->written;
    }
    if (by_scaler(step) && LOAD(state.views[d].zoomed)==step) STORE(state.views[d].confirmed,step);
}

static __attribute__((noinline)) int code_known(void)
{
    if (!state.code_check) {
        state.code_check=GOOD;
        for (u32 i=0;i<sizeof(native_code)/sizeof(*native_code);++i) {
            u32 hash=HASH_START;
            for (u32 at=0;at<native_code[i].bytes;++at) hash=(hash^BYTE(native_code[i].start+at))*HASH_STEP;
            if (hash!=native_code[i].hash) state.code_check=BAD;
        }
    }
    return state.code_check==GOOD;
}

/* At the first press of the button, long after Open Gate has copied the same
 * native functions. A busy installer is asked again in the next pass. */
static int hooks_ready(void)
{
    if (!code_known()) return 0;
    int ready=1;
    for (u32 i=0;i<ZOOM_SITES;++i) {
        if (state.hooks[i]==Z72_INLINE_BUSY)
            state.hooks[i]=z72_inline_call_install_verified(&sites[i],(u32)frame_submit);
        if (state.hooks[i]==Z72_INLINE_BUSY) ready=0;
    }
    return ready;
}

static u32 source_number(u32 source)
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (source==(z72_crop_sources[i].width|((u32)z72_crop_sources[i].height<<16))) return i+1u;
    return 0;
}

/* GUI task. */
void tele_zoom_update(void)
{
    u32 step=LOAD(state.step);
    if (step && tele_choice()!=factors[step]) {
        STORE(state.step,ZOOM_OFF);
        step=ZOOM_OFF;
    }
    if (!step) {
        STORE(wanted,0);
        return;
    }
    const u32 output=z72_settled_output(),number=source_number(z72_xpan_live_source());
    const int live=z72_xpan_photo_live();
    /* Follow the crop in use, so the screen always shows what a photo keeps. */
    const u32 missing=(number ? 0 : ZOOM_NO_SOURCE)|(z72_xpan_capture_area()==area_of(step) ? 0 : ZOOM_NOT_CROPPED);
    const int ready=!missing && hooks_ready();
    const u32 d=display_of(output);
    /* Menus, playback and the change between displays do not end a step. The
     * submitting task looks at each frame itself. */
    STORE(wanted,ready ? step|(number<<8)|(LOAD(presses)<<16) : 0);
    state.why[step]=missing|(output ? 0 : ZOOM_NO_OUTPUT)|(live ? 0 : ZOOM_NOT_LIVE)|
        (missing || ready ? 0 : ZOOM_NO_HOOKS)|(refuses(d,step) ? ZOOM_REFUSED : 0);

    /* No new frame soon after the first change: this step stops the picture.
     * Later pauses are normal, for example during a long exposure. */
    /* Only time in which this task really runs: it pauses in playback. */
    static u32 waited,watched,last_pass;
    const u32 now=clock_ms(),frames=LOAD(state.views[d].frames),pass=now-last_pass;
    last_pass=now;
    waited+=pass<PASS_MS ? pass : PASS_MS;
    struct zoom_trial *t=&state.trials[d][step-1u];
    if (frames!=watched || !ready || !output || !live || !t->zoomed || t->zoomed>=PROVEN_FRAMES || !z72_photo_capture_idle()) {
        watched=frames;
        waited=0;
    } else if (waited>NO_FRAMES_MS && !refuses(d,step)) {
        t->ended=ZOOM_NO_FRAMES;
        __atomic_fetch_or(&refused[d],1u<<step,__ATOMIC_ACQ_REL);
        STORE(state.views[d].zoomed,0);
        STORE(state.views[d].confirmed,0);
    }
}

int tele_zoom_running(void)
{
    const u32 output=z72_settled_output(),step=LOAD(state.step);
    return step && output && !WORD(MOVIE) && LOAD(state.views[display_of(output)].zoomed)==step;
}

const struct zoom_plan *tele_zoom_boxes(u32 output)
{
    if (output!=Z72_LCD_OUTPUT && output!=Z72_EVF_OUTPUT) return 0;
    const u32 d=display_of(output),step=LOAD(state.step);
    const struct zoom_plan *plan=current(d);
    if (!step || !plan || WORD(MOVIE) || LOAD(state.views[d].confirmed)!=step) return 0;
    struct zoom_trial *t=&state.trials[d][step-1u];
    if (!t->boxes++) t->first_box=clock_ms();
    return plan;
}

/* The task that shows frames. The camera could still write into a frame that
 * it has handed over. Then the enlarged picture is lost, and this counts it.
 * It takes no lock, so that it never keeps a new frame from being enlarged. */
void tele_zoom_shown(u32 route,u32 frame)
{
    const u32 d=route==2u ? ZOOM_EVF : ZOOM_LCD,step=LOAD(state.views[d].zoomed),index=LOAD(active[d]);
    if (!step || by_scaler(step) || !index || WORD(MOVIE)) return;
    const struct zoom_plan *plan=&plans[d][index-1u];
    const struct enlarge_shape *s=&shapes[d][index-1u];
    /* The queued frame starts with a word of its own, then the submitted ones. */
    const u32 *surface=(const u32 *)(frame+4u);
    if (step_of(made_for[d])!=step || !plan->ratio || surface[0]>>16!=s->pitch ||
        ((surface[2]>>16)|(surface[3]<<16))!=plan->native.size ||
        !frame_memory(surface[5],s->pitch*(s->top+s->height))) return;
    const u32 intact=enlarge_intact(s,surface[5]);
    struct zoom_trial *t=&state.trials[d][step-1u];
    if (LOAD(active[d])!=index) return;
    ++*(intact==3u ? &t->shown : intact==2u ? &t->lost_first : intact==1u ? &t->lost_last : &t->lost);
}
