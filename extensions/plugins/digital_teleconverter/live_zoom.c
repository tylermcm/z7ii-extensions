/* SPDX-License-Identifier: MIT */
/* Test version: does the camera enlarge live view when it gets a smaller part
 * of a frame for the same place on the screen? Frame memory is never changed. */
#include "live_zoom.h"
#include "display_state.h"
#include "live_frame.h"
#include "photo_capture_state.h"
#include "teleconverter.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(volatile u16 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),x,__ATOMIC_RELEASE)
#define ORDER() __asm__ volatile("dmb ish" ::: "memory")

enum {
    SUBMIT=0x102692cbu, HASH_START=2166136261u, HASH_STEP=16777619u, GOOD=1, BAD=2,
    /* Native frame queues: eight descriptors, and three more that are in use. */
    LCD_QUEUE=0xb1d697dcu, EVF_QUEUE=0xb1d6ad3cu, CELLS=0xf8, CELL_BYTES=0x88, QUEUED=8, IN_USE=3,
    CROPPED=1, NV12=2, SURFACE_WORDS=7, RECT_WORDS=8, HEAP=0xb1800000u, HEAP_END=0xb5f00000u,
    /* Display registers. */
    DRIVER=0xb180856cu, BANK=0x20140000u, SIZE=0x204, SCALER=0x400, SCALE_X=0x404, SCALE_Y=0x408, PLACE=0x600,
    RATIO_BITS=0x1f1f, SAME_SIZE=0x101,
    /* Watch this many frames before changing the first one. */
    MOST_BORDER=48, MATCHES=20, NO_MATCH_FRAMES=90, STEADY=3, MOST_PLAIN=40,
    PROVEN_FRAMES=20, NO_FRAMES_MS=1000,
    SUBMIT_CALL=1, QUEUE_EDIT=2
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
    [ZOOM_OFF]=TELE_OFF, [ZOOM_2_0]=TELE_2_0, [ZOOM_1_4]=TELE_1_4, [ZOOM_2_0_SCALER]=TELE_2_0
};

static struct zoom_log state;
static struct zoom_plan plans[ZOOM_DISPLAYS][2];
static u32 active[ZOOM_DISPLAYS];   /* One plus the index of the plan in use. */
static u32 running[ZOOM_DISPLAYS];  /* The step of that plan, and the picture size it was made for. */
static u32 made_for[ZOOM_DISPLAYS];
static u32 refused[ZOOM_DISPLAYS];  /* Steps that stopped the picture, as bits. */
static u32 asked;
/* What the submit calls passed on, for comparison with the frame that arrives. */
static struct { u32 y,uv,site,route; struct zoom_picture picture; u32 words[SURFACE_WORDS]; } submitted[8];
static u32 submit_count;
static u32 plain_run[ZOOM_DISPLAYS];  /* Frames without our crop in a row. */
/* Display task only: the scalers this module switched on, one for each register bank. */
static struct { u32 on,ratio,size,x,y; } forced[2];
#define FORCED(bank) forced[((bank)-BANK)/0x4000u]

const struct zoom_log *tele_zoom_log(void) { return &state; }
u32 tele_zoom_step(void) { return LOAD(state.step); }

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }
static u32 display_of(u32 output) { return output==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD; }

static const struct zoom_plan *current(u32 display)
{
    const u32 index=LOAD(active[display]);
    return index ? &plans[display][index-1u] : 0;
}

static struct zoom_trial *trial(u32 display)
{
    const u32 step=LOAD(running[display]);
    return &state.trials[display][step ? step-1u : 0];
}

static int same(const struct zoom_picture *a,const struct zoom_picture *b)
{
    return a->size==b->size && a->corner==b->corner && a->start==b->start && a->end==b->end;
}

void tele_zoom_stop(void) { STORE(state.step,ZOOM_OFF); }

u32 tele_zoom_next(u32 factor)
{
    const u32 before=LOAD(state.step);
    u32 next=before && factors[before]==factor ? (before+1u)%ZOOM_STEPS : ZOOM_2_0;
    asked=clock_ms();
    ++state.pressed[next];
    STORE(state.step,next);
    return factors[next];
}

/* The words at descriptor+0xc..+0x14, which the submit call has at surface+8. */
static struct zoom_picture picture_of(u32 a,u32 b,u32 c,u32 start,u32 end)
{
    return (struct zoom_picture){(a>>16)|(b<<16),(b>>16)|(c<<16),start,end};
}

static u32 active_view(u32 display)
{
    return z72_settled_output()==(display==ZOOM_EVF ? Z72_EVF_OUTPUT : Z72_LCD_OUTPUT) && z72_xpan_photo_live();
}

static u32 frame_submit(u32 route,u32 config,const u32 *rect,const u32 *surface,u32 owner,u32 secondary)
{
    typedef u32 (*submit_fn)(u32,u32,const u32 *,const u32 *,u32,u32);
    const submit_fn native=(submit_fn)SUBMIT;
    const u32 from=(u32)__builtin_return_address(0)&~1u;
    /* Movies use the same calls. They never pass this line changed. */
    if (WORD(0xb25519b8u) || !LOAD(state.step)) {
        /* This frame leaves no note, so an older note for its memory is wrong now. */
        STORE(submit_count,0);
        return native(route,config,rect,surface,owner,secondary);
    }
    u32 site=0;
    while (site<ZOOM_SITES && from!=sites[site].site+4u) ++site;
    if (site==ZOOM_SITES) return native(route,config,rect,surface,owner,secondary);
    ++state.calls[secondary!=0][site];
    state.routes[site]|=1u<<(route<31u ? route : 31u);
    if (secondary) return native(route,config,rect,surface,owner,secondary);

    struct zoom_picture picture=picture_of(surface[2],surface[3],surface[4],rect[6],rect[7]);
    u32 image[2*SURFACE_WORDS],target[RECT_WORDS],changed=0;
    for (u32 d=0;d<ZOOM_DISPLAYS && !changed;++d) {
        const struct zoom_plan *plan=current(d);
        const struct zoom_view *view=&state.views[d];
        if (!plan || !(LOAD(view->method)&SUBMIT_CALL) || view->matched[site]<MATCHES ||
            view->route[site]!=route || !same(&picture,&plan->native) || !active_view(d)) continue;
        /* Native code needs seven words. Pass a few more of its own, if they can be read. */
        const int more=(u32)surface>=HEAP && (u32)surface<=HEAP_END-sizeof(image);
        for (u32 i=0;i<2u*SURFACE_WORDS;++i) image[i]=i<SURFACE_WORDS || more ? surface[i] : 0;
        for (u32 i=0;i<RECT_WORDS;++i) target[i]=rect[i];
        picture=plan->shown;
        image[2]=(image[2]&0xffffu)|(picture.size<<16);
        image[3]=(picture.size>>16)|(picture.corner<<16);
        image[4]=(image[4]&0xffff0000u)|(picture.corner>>16);
        target[6]=picture.start;
        target[7]=picture.end;
        ++trial(d)->submits[site];
        changed=d+1u;
    }
    const u32 slot=__atomic_fetch_add(&submit_count,1,__ATOMIC_RELAXED)%8u;
    STORE(submitted[slot].y,0);
    submitted[slot].uv=surface[6];
    submitted[slot].site=site;
    submitted[slot].route=route;
    submitted[slot].picture=picture;
    for (u32 i=0;i<SURFACE_WORDS;++i) submitted[slot].words[i]=surface[i];
    STORE(submitted[slot].y,surface[5]);
    if (!changed) return native(route,config,rect,surface,owner,secondary);
    const u32 result=native(route,config,target,image,owner,secondary);
    trial(changed-1u)->answer=result;
    return result;
}

static int cell(u32 root,u32 frame)
{
    return frame>=root+CELLS && frame<root+CELLS+QUEUED*CELL_BYTES && !((frame-root-CELLS)%CELL_BYTES);
}

/* Compare the frame that reached the display with the submit call that made it. */
static void compare(struct zoom_view *view,u32 frame,const struct zoom_picture *picture)
{
    const u32 y=WORD(frame+0x18u),count=LOAD(submit_count);
    for (u32 age=1;age<=8u && age<=count;++age) {
        const u32 slot=(count-age)%8u;
        if (LOAD(submitted[slot].y)!=y) continue;
        const u32 site=submitted[slot].site;
        if (view->matched[site]>=MATCHES) return;
        const int equal=submitted[slot].uv==WORD(frame+0x1cu) && same(&submitted[slot].picture,picture) &&
            submitted[slot].words[0]==WORD(frame+4u) &&
            (!view->matched[site] || view->route[site]==submitted[slot].route);
        if (equal) {
            view->route[site]=submitted[slot].route;
            ++view->matched[site];
            return;
        }
        /* Start again: only frames that match in a row count. */
        view->matched[site]=0;
        if (!view->wrong[site]++) {
            for (u32 i=0;i<SURFACE_WORDS;++i) {
                view->difference.submitted[i]=submitted[slot].words[i];
                view->difference.shown[i]=WORD(frame+4u+4u*i);
            }
            view->difference.submitted[7]=submitted[slot].picture.start;
            view->difference.submitted[8]=submitted[slot].picture.end;
            view->difference.submitted[9]=site;
            view->difference.submitted[10]=submitted[slot].route;
            view->difference.shown[7]=picture->start;
            view->difference.shown[8]=picture->end;
            view->difference.shown[9]=WORD(frame+0x6cu);
            view->difference.shown[10]=view->route[site];
        }
        return;
    }
    ++view->unknown;
}

/* The display has taken this frame out of its queue. */
void tele_zoom_frame(u32 route,u32 frame)
{
    const u32 d=route==2u ? ZOOM_EVF : ZOOM_LCD,step=LOAD(state.step);
    struct zoom_view *view=&state.views[d];
    if (!step || !cell(d==ZOOM_EVF ? EVF_QUEUE : LCD_QUEUE,frame) || WORD(frame)!=CROPPED || HALF(frame+4u)!=NV12) {
        STORE(view->zoomed,0);
        return;
    }
    const struct zoom_picture picture=picture_of(WORD(frame+0xcu),WORD(frame+0x10u),WORD(frame+0x14u),
                                                 WORD(frame+0x70u),WORD(frame+0x74u));
    const struct zoom_plan *plan=current(d);
    const int zoomed=plan && same(&picture,&plan->shown);
    const u32 now=clock_ms(),gap=now-view->last;
    STORE(view->zoomed,zoomed);
    /* A frame enlarged a moment ago is not a normal one. */
    if (!zoomed && !same(&picture,&plans[d][0].shown) && !same(&picture,&plans[d][1].shown)) {
        if (same(&picture,&view->native)) {
            if (view->steady<STEADY) STORE(view->steady,view->steady+1u);
        } else {
            STORE(view->steady,0);
            STORE(view->sequence,view->sequence+1u);
            ORDER();
            view->native=picture;
            ORDER();
            STORE(view->sequence,view->sequence+1u);
        }
    }
    /* Another call can take over later, for example with another image area. */
    if (!(LOAD(view->method)&QUEUE_EDIT)) compare(view,frame,&picture);
    if (plan) {
        struct zoom_trial *t=trial(d);
        if (zoomed) {
            if (!t->zoomed) t->first=now;
            t->last=now;
            ++t->zoomed;
            STORE(plain_run[d],0);
        } else {
            ++t->plain;
            STORE(plain_run[d],plain_run[d]+1u);
        }
        if (t->zoomed+t->plain>1u && gap>t->gap) t->gap=gap;
    }
    ++view->frames;
    STORE(view->last,now);
}

/* Frames that do not pass the submit calls above can still be changed while
 * they wait. In this order, a half-changed descriptor stays inside its frame. */
static void edit_queue(u32 d,const struct zoom_plan *plan)
{
    const u32 root=d==ZOOM_EVF ? EVF_QUEUE : LCD_QUEUE;
    if (WORD(root+0xcu)!=QUEUED) return;
    for (u32 i=0;i<QUEUED+IN_USE;++i) {
        const u32 at=WORD(root+(i<QUEUED ? 0x10u+4u*i : 0x714u+4u*(i-QUEUED)));
        if (!cell(root,at) || WORD(at)!=CROPPED || HALF(at+4u)!=NV12) continue;
        const struct zoom_picture picture=picture_of(WORD(at+0xcu),WORD(at+0x10u),WORD(at+0x14u),
                                                     WORD(at+0x70u),WORD(at+0x74u));
        if (!same(&picture,&plan->native)) continue;
        HALF(at+0xeu)=(u16)plan->shown.size;
        WORD(at+0x10u)=(plan->shown.size>>16)|(plan->shown.corner<<16);
        HALF(at+0x14u)=(u16)(plan->shown.corner>>16);
        WORD(at+0x70u)=plan->shown.start;
        WORD(at+0x74u)=plan->shown.end;
        ORDER();
        ++trial(d)->edits;
    }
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

/* Only undo what is still ours. Native code may have set all, some or none of
 * these registers since. With a ratio of its own, the scaler is its own, too. */
static void release_scaler(u32 bank)
{
    const u32 ours=FORCED(bank).ratio,x=WORD(bank+SCALE_X)&RATIO_BITS,y=WORD(bank+SCALE_Y)&RATIO_BITS;
    if ((x==ours || x==SAME_SIZE) && (y==ours || y==SAME_SIZE)) {
        if (WORD(bank+SCALER)==1u) WORD(bank+SCALER)=0;
        if (x==ours) WORD(bank+SCALE_X)=FORCED(bank).x;
        if (y==ours) WORD(bank+SCALE_Y)=FORCED(bank).y;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    FORCED(bank).on=0;
}

/* Display task, before the native handler. */
void tele_zoom_before(enum z72_display_channel channel,void *message)
{
    const u32 step=LOAD(state.step),address=(u32)message,held=forced[0].on || forced[1].on;
    if (channel!=Z72_DISPLAY_SECONDARY || (!step && !held)) return;
    if ((address&3u) || address<0xb0000000u || address>0xc0000000u-24u) return;
    if (!zoom_picture_command(WORD(address+16u))) return;
    u32 d;
    const u32 bank=register_bank(&d);
    if (!bank) return;
    const struct zoom_plan *plan=current(d);
    const int live=plan && active_view(d);
    /* The next picture has its normal size again: scaler off first. */
    if (FORCED(bank).on && (step!=ZOOM_2_0_SCALER || !live || LOAD(running[d])!=step ||
                            !LOAD(state.views[d].zoomed) || plan->ratio!=FORCED(bank).ratio)) release_scaler(bank);
    /* The other display is not running. Its scaler has to wait until it is. */
    if (FORCED(bank^0x4000u).on) ++trial(d)->pending;
    if (live && step && (LOAD(state.views[d].method)&QUEUE_EDIT)) edit_queue(d,plan);
}

/* Within five percent of the wanted ratio, or more. The camera may always use
 * its scaler for a display, with a ratio that does not follow our crop. */
static int enlarges(u32 ratio,u32 wanted)
{
    return (ratio&31u)*(wanted>>8)*20u>=(wanted&31u)*(ratio>>8)*19u;
}

/* Display task, after the native handler. Look at what it did with our crop. */
void tele_zoom_after(u32 command,u32 result)
{
    (void)result;
    const u32 step=LOAD(state.step);
    if ((!step && !forced[0].on && !forced[1].on) || !zoom_picture_command(command)) return;
    u32 d;
    const u32 bank=register_bank(&d);
    if (!bank) return;
    /* Another picture than the one our scaler is for: it goes off at once. */
    if (FORCED(bank).on && (!step || (WORD(bank+SIZE)&0x3fffffffu)!=FORCED(bank).size)) release_scaler(bank);
    if (!step) return;
    const struct zoom_plan *plan=current(d);
    /* Right after the button, the plan is still the one of the step before. */
    if (!plan || LOAD(running[d])!=step || !LOAD(state.views[d].zoomed) || !active_view(d)) return;
    struct zoom_trial *t=trial(d);
    u32 *seen=t->registers;
    seen[0]=WORD(bank+SIZE);
    seen[1]=WORD(bank+SCALER);
    seen[2]=WORD(bank+SCALE_X);
    seen[3]=WORD(bank+SCALE_Y);
    seen[4]=WORD(bank+PLACE);
    const u32 x=seen[2]&RATIO_BITS,y=seen[3]&RATIO_BITS;
    const int ours=(seen[0]&0x3fffffffu)==plan->shown.size;
    const u32 again=FORCED(bank).on;
    if (ours && seen[1]==1u && enlarges(x,plan->ratio) && enlarges(y,plan->ratio)) {
        ++t->scaled;
        STORE(state.views[d].confirmed,step);
        return;
    }
    STORE(state.views[d].confirmed,0);
    if (!ours) {
        ++t->other;
        return;
    }
    ++t->unscaled;
    /* Last step only. The camera already shows our crop at its own size, and
     * these three registers enlarge it. No address, size or place is written. */
    if (step!=ZOOM_2_0_SCALER || (seen[1] && !again) || !(WORD(bank+0x110u)&1u) ||
        (x!=SAME_SIZE && !(again && x==FORCED(bank).ratio)) ||
        (y!=SAME_SIZE && !(again && y==FORCED(bank).ratio))) return;
    if (!again) {
        FORCED(bank).x=seen[2];
        FORCED(bank).y=seen[3];
        FORCED(bank).ratio=plan->ratio;
        FORCED(bank).size=plan->shown.size;
        FORCED(bank).on=1;
    }
    WORD(bank+SCALE_X)=(seen[2]&~(u32)RATIO_BITS)|plan->ratio;
    WORD(bank+SCALE_Y)=(seen[3]&~(u32)RATIO_BITS)|plan->ratio;
    __asm__ volatile("dsb sy" ::: "memory");
    WORD(bank+SCALER)=1;
    __asm__ volatile("dsb sy" ::: "memory");
    ++t->forced;
    STORE(state.views[d].confirmed,step);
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
 * the photo or slightly more, never less than 99.7 percent of it. */
static __attribute__((target("hwdiv"))) int make_plan(const struct zoom_picture *native,u32 area,u32 source,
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
                const u32 tx=x0+(across-tw)/2u,ty=y0+(down-th)/2u;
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
    if (state.frame_hook==Z72_INLINE_BUSY) state.frame_hook=z72_live_frame_install();
    if (state.frame_hook!=Z72_INLINE_READY) return 0;
    if (!code_known()) return 1;
    int ready=1;
    for (u32 i=0;i<ZOOM_SITES;++i) {
        if (state.hooks[i]==Z72_INLINE_BUSY)
            state.hooks[i]=z72_inline_call_install_verified(&sites[i],(u32)frame_submit);
        if (state.hooks[i]==Z72_INLINE_BUSY) ready=0;
    }
    return ready;
}

static int steady_picture(const struct zoom_view *view,struct zoom_picture *out)
{
    const u32 before=LOAD(view->sequence);
    if ((before&1u) || LOAD(view->steady)<STEADY) return 0;
    *out=view->native;
    ORDER();
    return LOAD(view->sequence)==before;
}

static void retire(u32 display)
{
    STORE(active[display],0);
    STORE(state.views[display].confirmed,0);
    state.views[display].since=0;
}

/* Which way changes the frames of this display? */
static void choose_method(struct zoom_view *view,const struct zoom_trial *t,u32 plain_now)
{
    if (!view->method) {
        for (u32 i=0;i<ZOOM_SITES;++i)
            if (view->matched[i]>=MATCHES) {
                STORE(view->method,SUBMIT_CALL);
                return;
            }
        if (view->frames+1u-view->since>=NO_MATCH_FRAMES) STORE(view->method,QUEUE_EDIT);
        return;
    }
    if (view->method==SUBMIT_CALL && t && (plain_now>=MOST_PLAIN || (t->plain>=MOST_PLAIN && t->plain>t->zoomed/2u)))
        STORE(view->method,SUBMIT_CALL|QUEUE_EDIT);
}

/* GUI task. */
void tele_zoom_update(void)
{
    const u32 step=LOAD(state.step);
    if (step && tele_choice()!=factors[step]) {
        tele_zoom_stop();
        return;
    }
    const u32 output=z72_settled_output(),d=display_of(output),source=z72_xpan_live_source();
    const u32 area=factors[step]==TELE_2_0 ? Z72_VIEW_TELE_2_0 : Z72_VIEW_TELE_1_4;
    /* Follow the crop in use, so the screen always shows what a photo keeps. */
    const u32 missing=!step ? 0 : (output ? 0 : ZOOM_NO_OUTPUT)|(source ? 0 : ZOOM_NO_SOURCE)|
        (z72_xpan_capture_area()==area ? 0 : ZOOM_NOT_CROPPED)|(z72_xpan_photo_live() ? 0 : ZOOM_NOT_LIVE);
    const int wanted=step && !missing;
    for (u32 i=0;i<ZOOM_DISPLAYS;++i)
        if (!wanted || i!=d) retire(i);
    if (!step) return;
    state.why[step]=missing ? missing : !hooks_ready() ? ZOOM_NO_HOOKS : refused[d]&(1u<<step) ? ZOOM_REFUSED : 0;
    if (state.why[step]&~(u32)ZOOM_REFUSED) return;
    if (state.why[step]) {
        retire(d);
        return;
    }

    struct zoom_view *view=&state.views[d];
    struct zoom_trial *t=&state.trials[d][step-1u];
    const u32 now=clock_ms();
    const struct zoom_plan *plan=current(d);
    if (plan && (running[d]!=step || made_for[d]!=source)) {
        retire(d);
        plan=0;
    }
    if (!view->since) view->since=view->frames+1u;
    choose_method(view,plan ? t : 0,LOAD(plain_run[d]));
    if (!view->method) return;

    /* No new frame soon after the first change: this step stops the picture.
     * Later pauses are normal, for example during a long exposure. */
    static u32 watch;
    u32 changed=t->edits;
    for (u32 i=0;i<ZOOM_SITES;++i) changed+=t->submits[i];
    if (!plan || !changed || !z72_photo_capture_idle()) watch=now;
    if (plan && t->zoomed<PROVEN_FRAMES && now-watch>NO_FRAMES_MS && now-LOAD(view->last)>NO_FRAMES_MS) {
        t->ended=ZOOM_NO_FRAMES;
        refused[d]|=1u<<step;
        retire(d);
        return;
    }
    struct zoom_picture native;
    if (!steady_picture(view,&native) || (plan && same(&native,&plan->native))) return;
    /* Always the other one. Frames made with the plan before may still wait. */
    static u32 last_plan[ZOOM_DISPLAYS];
    const u32 index=last_plan[d]^=1u;
    STORE(active[d],0);
    ORDER();
    if (!make_plan(&native,area,source,&plans[d][index])) {
        t->ended=ZOOM_NO_RATIO;
        t->plan.native=native;
        return;
    }
    u32 *longest=state.longest[d][step-1u];
    if (t->zoomed>longest[0]) {
        longest[0]=t->zoomed;
        longest[1]=t->plain;
        longest[2]=t->gap;
        longest[3]=t->scaled;
        longest[4]=t->unscaled;
        longest[5]=t->other;
        longest[6]=t->first-t->asked;
        longest[7]=t->boxes ? t->first_box-t->asked : 0;
    }
    const u32 tries=t->tries;
    for (u32 i=0;i<sizeof(*t)/4u;++i) ((volatile u32 *)t)[i]=0;
    t->tries=tries+1u;
    t->asked=asked;
    t->begun=now;
    t->plan=plans[d][index];
    made_for[d]=source;
    STORE(plain_run[d],0);
    STORE(running[d],step);
    watch=now;
    STORE(active[d],index+1u);
}

int tele_zoom_running(void)
{
    const u32 output=z72_settled_output(),d=display_of(output);
    return LOAD(state.step) && output && current(d) && trial(d)->zoomed;
}

const struct zoom_plan *tele_zoom_boxes(u32 output)
{
    if (output!=Z72_LCD_OUTPUT && output!=Z72_EVF_OUTPUT) return 0;
    const u32 d=display_of(output),step=LOAD(state.step);
    const struct zoom_plan *plan=current(d);
    if (!step || !plan || LOAD(state.views[d].confirmed)!=step) return 0;
    struct zoom_trial *t=trial(d);
    if (!t->boxes++) t->first_box=clock_ms();
    return plan;
}
