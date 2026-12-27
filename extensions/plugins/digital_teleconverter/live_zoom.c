/* SPDX-License-Identifier: MIT */
/* Enlarged live view. Each frame goes to the display queue with only its
 * middle marked for display, and the display's own scaler enlarges that. The
 * camera never uses this scaler: live view, its magnifier, and playback are
 * shown 1:1. So this file switches it on and off.
 *
 * Seen on a Z 7II: with the scaler on, the camera went on with frames of the
 * same size, but dropped a frame of the normal size. The display then stayed
 * on one old frame. So the scaler goes off before native code can show
 * anything else, and comes back only when one of our frames is on display.
 *
 * Without the scaler, the middle would be a small picture in the first corner
 * of the display. The memory holds the whole frame, so the display then gets
 * that instead, in its normal size and place. Native code finds the registers
 * as after a normal frame. */
#include "live_zoom.h"
#include "display_state.h"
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
    MOVIE=0xb25519b8u, NV12=2, SURFACE_WORDS=7, RECT_WORDS=8, HEAP=0xb1800000u, HEAP_END=0xb5f00000u,
    /* Display registers. */
    DRIVER=0xb180856cu, DRIVER_0=0xb1801250u, DRIVER_1=0xb180126cu, BANK=0x20140000u, LAYER_ON=0x110, SIZE=0x204, PLANE=0x210, PLANE_IN_USE=0x260,
    COLOR=0x10,     /* From the register of the first plane to that of the second. */
    SCALER=0x400, SCALE_X=0x404, SCALE_Y=0x408, PLACE=0x600,
    RATIO_BITS=0x1f1f, SAME_SIZE=0x101, SIZE_BITS=0x3fffffff,
    MOST_BORDER=48, SENT=16, PROVEN_FRAMES=20, SEEN_REFRESHES=8, MISSED_REFRESHES=16, MOST_ATTEMPTS=3, NO_FRAMES_MS=1000, PASS_MS=100,
    MOST_BEHIND=8,  /* The display shows an older frame than this: something holds it. */
    /* A new picture is on its way to the display. If ours stays on it for
     * longer than this, the scaler stays off: refreshes after a frame of
     * another size, or time after live view has ended. In a log, photos came
     * 130 to 270 ms after the camera had switched to playback. Do not wait for
     * them with the scaler on: by the counts in that log, the camera probably
     * takes a larger picture only if the scaler was off before. */
    CHANGE_REFRESHES=3, LEAVE_MS=100,
    /* Live view stops with a message that is no picture, about 100 ms before the
     * camera notes the playback or menu that follows. The GUI task may run only
     * every 250 ms. */
    STAY_MS=300,
    STILL_MS=200,   /* The camera shows a still picture some messages after it was announced. */
    /* Time to enlarge the picture. The next GUI pass after it, on the camera
     * some 100 to 200 ms apart, shows normal frames with the dark frame instead. */
    START_MS=250,
    TRACE_MESSAGES=12
};
enum { OURS=1, LEFT };  /* The scaler: on for our frame, or off for good although that frame is still on display. */

/* The calls that hand a finished frame to the display queue. The first five are
 * in the two native functions Open Gate also uses, and the hashes cover them. */
static const struct { u32 start,bytes,hash; } native_code[]={
    {0x10269566u,0x124u,0xe5acc702u}, {0x10269a6eu,0x2c8u,0xeab9dcd3u}
};
enum { ISLAND=0x100ffed0u };  /* One for all: they call the same function, which knows the call by its return address. The build check knows the name. */
static const struct z72_inline_site same_target_sites[ZOOM_SITES]={
    {.site=0x1026961eu,.original=0xfe54f7ffu,.continuation=0,.island=ISLAND},
    {.site=0x10269666u,.original=0xfe30f7ffu,.continuation=0,.island=ISLAND},
    {.site=0x10269b82u,.original=0xfba2f7ffu,.continuation=0,.island=ISLAND},
    {.site=0x10269bd4u,.original=0xfb79f7ffu,.continuation=0,.island=ISLAND},
    {.site=0x10269cdcu,.original=0xfaf5f7ffu,.continuation=0,.island=ISLAND},
    /* A log showed one more caller, but not when the camera uses it. The hashes do
     * not cover it, so the others work without it if its call looks different. */
    {.site=0x10269a1eu,.original=0xfc54f7ffu,.continuation=0,.island=ISLAND}
};
static struct zoom_log state;
/* What the GUI task wants on the displays: step | size of the image area<<8,
 * as its number in z72_crop_sources plus one | number of the choice<<16.
 * Zero while there is no crop. */
static u32 wanted,presses,asked;
/* Written by the task that submits frames. Others read the plan in use. */
static struct zoom_plan plans[ZOOM_DISPLAYS][2];
static u32 active[ZOOM_DISPLAYS];   /* One plus the index of the plan in use. */
static u32 made_for[ZOOM_DISPLAYS];
static u32 refused[ZOOM_DISPLAYS];  /* Steps that did not work here, as bits. */
static u32 failed[ZOOM_DISPLAYS];   /* Enlarging was possible for START_MS, but has not started. */
static u32 stopped[ZOOM_DISPLAYS];  /* And the display was refreshed: it gets normal frames until the next attempt. */
static u32 changing;                /* One frame at a time. */
/* The first enlarged frame of the attempt, and the refreshes until then. */
static u32 began[ZOOM_DISPLAYS],seen[ZOOM_DISPLAYS];
/* Refreshes while a picture was on display, or while its registers could not be read. */
static u32 refreshed[ZOOM_DISPLAYS];
/* The latest frames of each display from the first enlarged one on: where the
 * shown part starts, its size and place on the screen. No ratio: a normal frame.
 * `color` and `whole` are the start of the second plane, and of both planes of
 * the whole frame. */
struct sent { u32 address,color,size,place,ratio,step,native_size,native_place,whole[2]; };
static struct sent sent[ZOOM_DISPLAYS][SENT];
static u32 sent_count[ZOOM_DISPLAYS];
/* Display task only: what this file changed in each set of registers, and for which display. */
static struct forced {
    u32 on,display,ratio,size,place,x,y,native_size,native_place;
    u32 shown,left;             /* Number of our frame on display, and of the one the scaler was given up for. */
    u32 waiting,since,refreshes; /* For another picture. */
    u32 paused;
    u32 stay,stay_since;        /* The latest frame at a message that is no picture: ours stay whole up to it. */
    struct sent whole;          /* The frame that this file shows whole, without the scaler. No address: none. */
} forced[2];
static struct { u32 seen,when,count; } still[ZOOM_DISPLAYS]; /* The latest still picture that was announced. */
/* Display task only: the registers that the last refresh showed to be
 * readable, or zero. The camera changes its own notes of the display in use at
 * other times than it switches the displays. */
static u32 awake,awake_display;         /* The registers, and the display that they belonged to. */
static u32 missed[ZOOM_DISPLAYS];       /* Refreshes in a row in which our scaler could not be set. */
static u32 plain[ZOOM_DISPLAYS];        /* Number of the latest normal frame seen on display. */
static u32 unseen[ZOOM_DISPLAYS];       /* The registers could not be read, or no picture was on display. */

const struct zoom_log *tele_zoom_log(void) { return &state; }
u32 tele_zoom_step(void) { return LOAD(state.step); }

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }
static u32 display_of(u32 output) { return output==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD; }
static u32 step_of(u32 want) { return want&255u; }
static int locked(void) { return !__atomic_exchange_n(&changing,1u,__ATOMIC_ACQUIRE); }

/* A new factor, from a button, the menu, or the card at power-on. */
static void choose(u32 factor)
{
    STORE(asked,clock_ms());
    /* Every choice is a new try. */
    for (u32 d=0;d<ZOOM_DISPLAYS;++d) STORE(refused[d],0);
    ++state.pressed[factor];
    STORE(presses,presses+1u);
    STORE(state.step,factor);
}

/* Live view of the photo mode with normal frames, as z72_xpan_photo_live(),
 * but also while a button changes a setting on top of it. */
static int zoomable(void)
{
    const u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    return !z72_photo_powering_off() && !WORD(MOVIE) && !BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu &&
        !*(const volatile u16 *)0xb202c016u && !WORD(0xb181dabcu) &&
        !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
}

/* The camera also sends messages that are no picture while it takes a photo. */
static int exposing(void)
{
    return BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) || WORD(0xb18693a8u) || WORD(0xb18693acu);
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

static u32 area_of(u32 step) { return step==TELE_2_0 ? Z72_VIEW_TELE_2_0 : Z72_VIEW_TELE_1_4; }

/* The crop in use. A new choice waits until earlier photos are finished, and
 * until then the screen keeps showing what the next photo will show. */
static u32 step_in_use(void)
{
    const u32 area=z72_xpan_capture_area();
    return area==Z72_VIEW_TELE_1_4 ? TELE_1_4 : area==Z72_VIEW_TELE_2_0 ? TELE_2_0 : tele_choice();
}

static int refuses(u32 d,u32 step) { return (LOAD(refused[d])>>step)&1u; }

/* Submitting task. A new press, image area or frame shape gets its plan with
 * its first frame, so no frame is ever changed with the plan of another.
 * Only with `changing` held. */
static const struct zoom_plan *plan_for(u32 d,u32 want,const struct zoom_picture *picture)
{
    static u32 latest[ZOOM_DISPLAYS];
    const u32 step=step_of(want),index=active[d];
    if (index && made_for[d]==want &&
        same(picture,&plans[d][index-1u].native)) return current(d);

    const struct z72_crop_source *from=&z72_crop_sources[((want>>8)&255u)-1u];
    const u32 source=from->width|((u32)from->height<<16);
    /* Always the other one: a reader may still use the plan before. */
    const u32 next=latest[d]^=1u;
    struct zoom_plan *plan=&plans[d][next];
    /* A picture with black bars inside the frame would have another shape. */
    const u32 across=(u16)picture->size*from->height,down=(picture->size>>16)*from->width;
    const int good=(across>down ? across-down : down-across)<=down/100u &&
        scaler_plan(picture,area_of(step),source,plan);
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
    STORE(made_for[d],want);
    STORE(active[d],next+1u);
    return good ? plan : 0;
}

/* Address of a pixel. The second plane has half as many lines of the same
 * length. As logged on both displays. */
static u32 plane_start(const u32 *surface,u32 plane,u32 corner)
{
    return surface[5u+plane]+(corner>>(16u+plane))*(surface[0]>>16)+(corner&0xffffu);
}

/* The display takes a frame from the queue later. This note tells what it was. */
static void note_frame(u32 d,const u32 *surface,const struct zoom_picture *native,const struct zoom_plan *plan,u32 step)
{
    const struct zoom_picture *picture=plan ? &plan->shown : native;
    const u32 count=sent_count[d];
    struct sent *note=&sent[d][count%SENT];
    STORE(note->address,0);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    note->size=picture->size;
    note->place=picture->start;
    note->ratio=plan ? plan->ratio : 0;
    note->step=step;
    note->native_size=native->size;
    note->native_place=native->start;
    note->color=plane_start(surface,1,picture->corner);
    note->whole[0]=plane_start(surface,0,native->corner);
    note->whole[1]=plane_start(surface,1,native->corner);
    STORE(note->address,plane_start(surface,0,picture->corner));
    STORE(sent_count[d],count+1u);
}

static u32 frame_submit(u32 route,u32 config,const u32 *rect,const u32 *surface,u32 owner,u32 secondary)
{
    typedef u32 (*submit_fn)(u32,u32,const u32 *,const u32 *,u32,u32);
    const submit_fn native=(submit_fn)SUBMIT;
    const u32 from=(u32)__builtin_return_address(0)&~1u;
    /* As logged on the camera. */
    const u32 d=route<=1u ? ZOOM_LCD : route==4u || route==5u ? ZOOM_EVF : ZOOM_DISPLAYS;
    /* Movies use the same calls. They never pass this line changed. */
    if (d==ZOOM_DISPLAYS || WORD(MOVIE) || (!LOAD(state.step) && !LOAD(sent_count[d])))
        return native(route,config,rect,surface,owner,secondary);
    u32 site=0;
    while (site<ZOOM_SITES && from!=same_target_sites[site].site+4u) ++site;
    struct zoom_view *view=&state.views[d];
    if (site<ZOOM_SITES) {
        ++state.calls[secondary!=0][site];
        state.routes[site]|=1u<<route;
    }
    if (secondary) view->second=surface[5];
    if (site==ZOOM_SITES || secondary) return native(route,config,rect,surface,owner,secondary);

    const struct zoom_picture picture=picture_of(surface,rect);
    ++view->frames;
    view->outputs=WORD(Z72_ACTIVE_OUTPUT_BITS);
    for (u32 i=0;i<SURFACE_WORDS;++i) view->surface[i]=surface[i];
    view->place[0]=picture.start;
    view->place[1]=picture.end;

    const u32 want=LOAD(wanted),step=step_of(want);
    const u32 named=WORD(Z72_ACTIVE_OUTPUT_BITS)&(d==ZOOM_EVF ? (u32)Z72_EVF_OUTPUT : (u32)Z72_LCD_OUTPUT);
    const struct zoom_plan *plan=0;
    struct zoom_picture shown={0};
    if (locked()) {
        if (want && named && !refuses(d,step) && !LOAD(stopped[d]) && (surface[0]&0xffffu)==NV12 && zoomable()) plan=plan_for(d,want,&picture);
        if (plan) {
            shown.size=plan->shown.size;
            shown.corner=plan->shown.corner;
            shown.start=plan->shown.start;
            shown.end=plan->shown.end;
        }
        /* Normal frames count too, but only after the first enlarged one. */
        if (plan || sent_count[d]) note_frame(d,surface,&picture,plan,step);
        STORE(changing,0);
    }
    if (!plan) {
        STORE(view->zoomed,0);
        STORE(view->confirmed,0);
        if (step && state.trials[d][step-1u].zoomed) ++state.trials[d][step-1u].plain;
        return native(route,config,rect,surface,owner,secondary);
    }
    struct zoom_trial *t=&state.trials[d][step-1u];
    const u32 ms=clock_ms();
    if (LOAD(view->zoomed)!=step || !t->zoomed || ms-t->last>START_MS) {
        STORE(began[d],ms);
        STORE(seen[d],LOAD(refreshed[d]));
    }
    if (!t->zoomed++) t->first=ms;
    else if (ms-t->last>t->gap) t->gap=ms-t->last;
    t->last=ms;
    STORE(view->zoomed,step);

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

/* Registers of the display in use, or zero while it is changing or off. There
 * are two sets, but they do not belong to one display each: on a Z 7II, the
 * viewfinder used the same set as the screen before it. */
static u32 register_bank(u32 *display)
{
    const u32 driver=WORD(DRIVER),evf=BYTE(0xb180854cu);
    if ((driver!=DRIVER_0 && driver!=DRIVER_1) || evf>1u) return 0;
    const u32 offset=driver==DRIVER_1 ? 0x4000u : 0;
    if (WORD(driver+4u)!=offset) return 0;
    if (!(WORD(Z72_ACTIVE_OUTPUT_BITS)&(evf ? (u32)Z72_EVF_OUTPUT : (u32)Z72_LCD_OUTPUT))) return 0;
    if ((WORD(BANK+offset+0x1100u)&255u)!=(evf ? 3u : 1u)) return 0;
    *display=evf ? ZOOM_EVF : ZOOM_LCD;
    return BANK+offset;
}

static u32 set_of(u32 bank) { return bank!=BANK; }

static void copy_note(struct sent *to,const struct sent *from)
{
    for (u32 i=0;i<sizeof(*to)/4u;++i) ((volatile u32 *)to)[i]=((const volatile u32 *)from)[i];
}

static u32 display_for(u32 command) { return (command&0xffffff00u)==0x42062000u ? ZOOM_EVF : ZOOM_LCD; }

static void change(u32 address,u32 bits,u32 value)
{
    WORD(address)=(WORD(address)&~bits)|value;
}

/* With another ratio than ours, native code uses the scaler itself.
 * Do not skip a write because the register already reads that way: it is not
 * known whether it shows the latest write or what the display uses now. */
static int scaler_off(u32 bank)
{
    const u32 s=set_of(bank),ours=forced[s].ratio,x=WORD(bank+SCALE_X)&RATIO_BITS,y=WORD(bank+SCALE_Y)&RATIO_BITS;
    if ((x!=ours && x!=SAME_SIZE) || (y!=ours && y!=SAME_SIZE)) return 0;
    WORD(bank+SCALER)=0;
    WORD(bank+SCALE_X)=forced[s].x;
    WORD(bank+SCALE_Y)=forced[s].y;
    __asm__ volatile("dsb sy" ::: "memory");
    forced[s].paused=1;
    return 1;
}

static u32 plane_register(u32 bank) { return bank+PLANE+4u*((WORD(bank+PLANE_IN_USE)>>16)&3u); }

/* Which of the latest frames is on display? One plus its number, or zero. */
static u32 shown_frame(u32 bank,u32 d,struct sent *out)
{
    const struct sent *whole=&forced[set_of(bank)].whole;
    const u32 count=LOAD(sent_count[d]),address=WORD(plane_register(bank));
    /* Shown whole by this file? A movie frame in the same memory has another
     * size or place. A newer normal frame there has its own note, found first. */
    const u32 ours=whole->address && address==whole->whole[0] && (WORD(bank+SIZE)&SIZE_BITS)==whole->native_size &&
        (WORD(bank+PLACE)&SIZE_BITS)==whole->native_place ? whole->address : address;
    for (u32 age=1;address && age<=SENT && age<=count;++age) {
        const struct sent *note=&sent[d][(count-age)%SENT];
        const u32 start=LOAD(note->address);
        if (start!=address && start!=ours) continue;
        copy_note(out,note);
        /* The memory may have been given to a newer frame while this was read. */
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        return note->address==start ? count-age+1u : 0;
    }
    return 0;
}

/* Our frame without the scaler: the whole of it, as native code shows a normal
 * one. The log shows that registers read back at once what was written. If this
 * one does not, a newer picture of native code could not be seen in it, so our
 * frame then stays as small as it is. */
static void show_whole(u32 bank)
{
    static u32 reads_back_late;
    struct forced *f=&forced[set_of(bank)];
    struct sent frame;
    const u32 plane=plane_register(bank);
    if (!scaler_off(bank) || reads_back_late || !shown_frame(bank,f->display,&frame) || !frame.ratio ||
        WORD(plane)!=frame.address) return;
    WORD(plane)=frame.whole[0];
    if (WORD(plane)!=frame.whole[0]) {
        reads_back_late=1;
        WORD(plane)=frame.address;
        return;
    }
    WORD(plane+COLOR)=frame.whole[1];
    change(bank+SIZE,SIZE_BITS,frame.native_size);
    change(bank+PLACE,SIZE_BITS,frame.native_place);
    __asm__ volatile("dsb sy" ::: "memory");
    copy_note(&f->whole,&frame);
}

/* Another picture is on display. */
static void release(u32 bank)
{
    const u32 s=set_of(bank);
    scaler_off(bank);
    if ((WORD(bank+SIZE)&SIZE_BITS)==forced[s].size) change(bank+SIZE,SIZE_BITS,forced[s].native_size);
    if ((WORD(bank+PLACE)&SIZE_BITS)==forced[s].place) change(bank+PLACE,SIZE_BITS,forced[s].native_place);
    __asm__ volatile("dsb sy" ::: "memory");
    forced[s].on=0;
    forced[s].waiting=0;
    forced[s].stay=0;
    forced[s].whole.address=0;
    ++state.views[forced[s].display].released;
}

static void read_registers(u32 bank,u32 out[5])
{
    out[0]=WORD(bank+SIZE);
    out[1]=WORD(bank+SCALER);
    out[2]=WORD(bank+SCALE_X);
    out[3]=WORD(bank+SCALE_Y);
    out[4]=WORD(bank+PLACE);
}

static int ram(u32 address,u32 bytes)
{
    return !(address&3u) && address>=0xb0000000u && address<=0xc0000000u-bytes;
}

/* The camera announces a still picture, such as a photo in playback, in the
 * list of one of these messages, and may show it with a later one. Without a
 * picture, the list has only overlays. Unknown: no such list. */
enum { UNKNOWN, OVERLAYS, STILL };
static int list_of(const volatile u32 *message)
{
    const u32 local=message[4]&255u,list=message[5];
    if ((local!=4u && local!=5u) || !ram(list,8)) return UNKNOWN;
    const u32 count=WORD(list),entries=WORD(list+4u);
    if (!count || count>5u || !ram(entries,count*8u)) return UNKNOWN;
    for (u32 i=0;i<count;++i)
        if (!(WORD(entries+8u*i)&255u)) return STILL;
    return OVERLAYS;
}

/* The scaler is set for every frame from the one on display to the newest.
 * Any of them may be the next one that native code takes. */
static int same_to_newest(u32 s)
{
    const u32 d=forced[s].display,count=LOAD(sent_count[d]);
    if (count-forced[s].shown>=MOST_BEHIND) return 0;
    for (u32 n=forced[s].shown;n!=count+1u;++n) {
        const struct sent *note=&sent[d][(n-1u)%SENT];
        if (note->ratio!=forced[s].ratio || note->size!=forced[s].size) return 0;
    }
    return 1;
}

/* A still picture was announced and may still have to come: for a short time,
 * and until live view goes on. */
static int still_expected(u32 d)
{
    if (still[d].seen && clock_ms()-still[d].when>=STILL_MS && LOAD(sent_count[d])!=still[d].count) still[d].seen=0;
    return still[d].seen!=0;
}

/* Display task, before the native handler. Leave the scaler on only for a
 * message that can show nothing but another frame of ours. */
void tele_zoom_before(enum z72_display_channel channel,void *message)
{
    if (channel!=Z72_DISPLAY_SECONDARY || !ram((u32)message,24)) return;
    const u32 command=((const volatile u32 *)message)[4],to=display_for(command);
    const int picture=zoom_picture_command(command);
    /* Before the first enlarged frame, do not even look at the lists. */
    const int list=picture && (LOAD(sent_count[ZOOM_LCD]) || LOAD(sent_count[ZOOM_EVF])) ? list_of(message) : UNKNOWN;
    /* This only reads the message, so it does not depend on the registers. */
    if (LOAD(sent_count[to]) && list==STILL) {
        still[to].count=LOAD(sent_count[to]);
        still[to].when=clock_ms();
        still[to].seen=1;
        ++state.views[to].stills;
        state.trace=TRACE_MESSAGES;
    }
    const u32 local=command&255u;
    /* The first refresh after such a message, with our scaler still set, maybe
     * for the other display. */
    if (!awake && picture && local>=0x1eu && (forced[0].on==OURS || forced[1].on==OURS) && BYTE(0xb180854cu)==to) {
        awake_display=to;
        awake=register_bank(&awake_display);
    }
    const u32 bank=awake,d=awake_display,s=set_of(bank);
    if (!bank) return;
    /* Pictures of the other display, overlays, and highlights arrive often and
     * put no other picture on this display. */
    const int often=picture || local==6u || local==7u;
    if (often && (to!=d || !picture || list==OVERLAYS)) return;
    /* Other messages are rare and may set up a display or turn it off. After
     * one of them, wait for the next refresh before touching a register. */
    if (!often) awake=0;
    if (forced[s].on!=OURS || !(WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)) return;
    if (often && forced[s].display==d && LOAD(state.step) && zoomable() && same_to_newest(s) && !still_expected(d)) {
        forced[s].waiting=0;
        return;
    }
    if (!forced[s].waiting) {
        forced[s].waiting=1;
        forced[s].since=clock_ms();
        forced[s].refreshes=0;
    }
    if (often && local>=0x1eu) ++forced[s].refreshes;
    show_whole(bank);
    /* Playback and menus change the view once, not twice. */
    if (!often && !exposing()) {
        /* Frames that still wait for the display, too. */
        forced[s].stay=LOAD(sent_count[forced[s].display]);
        forced[s].stay_since=clock_ms();
    }
    ++state.views[d].paused;
    state.trace=TRACE_MESSAGES;
}

/* If it worked before, it no longer does. */
static void not_used(u32 d)
{
    if (++missed[d]==MISSED_REFRESHES) STORE(state.views[d].confirmed,0);
}

/* The display can be used again: try at once, also after too many attempts. */
static void try_again(u32 d)
{
    unseen[d]=0;
    for (u32 i=0;i<ZOOM_STEPS-1u;++i)
        if (state.trials[d][i].ended==ZOOM_NOT_SHOWN) {
            state.trials[d][i].ended=ZOOM_RUNNING;
            __atomic_fetch_and(&refused[d],~(1u<<(i+1u)),__ATOMIC_ACQ_REL);
        }
    STORE(stopped[d],0);
}

/* Display task, after the native handler: scale our frame if it is on display. */
void tele_zoom_after(u32 command,u32 result)
{
    (void)result;
    if (!LOAD(sent_count[ZOOM_LCD]) && !LOAD(sent_count[ZOOM_EVF])) return;
    if (!zoom_picture_command(command)) return;
    if (state.trace) --state.trace;
    u32 d=display_for(command);
    struct zoom_view *view=&state.views[d];
    if (BYTE(0xb180854cu)!=d) return;
    const int known=awake && awake_display==d;
    /* Only a display that is on is refreshed. The others may come before that. */
    if ((command&255u)<0x1eu && !known) return;
    const u32 bank=register_bank(&d);
    const int on=bank && (WORD(bank+LAYER_ON)&1u);
    if ((command&255u)>=0x1eu && (!bank || on)) STORE(refreshed[d],refreshed[d]+1u);
    /* The camera now names another display or other registers, but these were just refreshed. */
    if (!bank && awake && forced[set_of(awake)].on==OURS && (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)) show_whole(awake);
    awake=bank;
    awake_display=d;
    if (!bank) {
        ++view->blind;
        unseen[d]=1;
        not_used(d);
        return;
    }
    view->bank=bank;
    /* The other display used these registers before, and our scaler may still be on. */
    const u32 s=set_of(bank);
    if (forced[s].on && forced[s].display!=d) release(bank);
    if (!on) {
        unseen[d]=1;
        return;
    }
    if (unseen[d]) try_again(d);
    struct sent frame;
    const u32 number=shown_frame(bank,d,&frame);
    if (!number) {
        still[d].seen=0;    /* The still picture has arrived. */
        ++view->unknown;
    }
    if (!number || !frame.ratio || !frame.step) {
        if (number) plain[d]=number;
        if (forced[s].on) release(bank);
        return;
    }
    /* A newer normal frame in the same memory was not taken after all. Do not go back to ours. */
    if (!forced[s].on && plain[d] && (int)(number-plain[d])<0) {
        if (WORD(plane_register(bank))==frame.address) show_whole(bank);
        return;
    }
    /* In both cases the whole frame is the right picture, so do not wait. */
    const int no_crop=!LOAD(state.step) || WORD(MOVIE);
    if (forced[s].on==LEFT && ((int)(number-forced[s].left)<=0 || still_expected(d) || no_crop)) {
        /* A newer one of ours, or native code has set the address again. */
        if (WORD(plane_register(bank))==frame.address) show_whole(bank);
        return;
    }
    /* Another picture should have replaced our frame by now, or a still picture
     * is about to. The camera may wait until the scaler is off, so it stays off
     * for this frame. */
    if (forced[s].on==OURS && forced[s].waiting && frame.ratio==forced[s].ratio && frame.size==forced[s].size &&
        ((!same_to_newest(s) && forced[s].refreshes>CHANGE_REFRESHES) || still_expected(d) || no_crop ||
         (!zoomable() && clock_ms()-forced[s].since>LEAVE_MS))) {
        show_whole(bank);
        forced[s].on=LEFT;
        forced[s].left=number;
        forced[s].waiting=0;
        ++view->left;
        return;
    }
    if (forced[s].on==OURS && forced[s].stay && (int)(number-forced[s].stay)<=0 && !exposing() &&
        (!zoomable() || clock_ms()-forced[s].stay_since<STAY_MS)) {
        if (WORD(plane_register(bank))==frame.address) show_whole(bank);
        return;
    }
    struct zoom_trial *t=&state.trials[d][frame.step-1u];
    u32 now[5];
    if (forced[s].on && (forced[s].ratio!=frame.ratio || forced[s].size!=frame.size)) release(bank);
    read_registers(bank,now);
    const u32 x=now[2]&RATIO_BITS,y=now[3]&RATIO_BITS;
    if (!forced[s].on) {
        if (now[1] || x!=SAME_SIZE || y!=SAME_SIZE) {
            ++t->foreign;
            not_used(d);
            return;
        }
        forced[s].display=d;
        forced[s].x=now[2];
        forced[s].y=now[3];
        forced[s].ratio=frame.ratio;
        forced[s].size=frame.size;
        forced[s].place=frame.place;
        forced[s].native_size=frame.native_size;
        forced[s].native_place=frame.native_place;
        forced[s].waiting=0;
        forced[s].paused=0;
        state.trace=TRACE_MESSAGES;
    }
    forced[s].on=OURS;
    forced[s].shown=number;
    missed[d]=0;
    if (!forced[s].paused && now[1]==1u && x==frame.ratio && y==frame.ratio && (now[0]&SIZE_BITS)==frame.size && (now[4]&SIZE_BITS)==frame.place) {
        ++t->kept;
    } else {
        for (u32 i=0;i<5u;++i) t->before[i]=now[i];
        change(bank+SCALE_X,RATIO_BITS,frame.ratio);
        change(bank+SCALE_Y,RATIO_BITS,frame.ratio);
        change(bank+SIZE,SIZE_BITS,frame.size);
        change(bank+PLACE,SIZE_BITS,frame.place);
        if (WORD(plane_register(bank))!=frame.address) {
            WORD(plane_register(bank))=frame.address;
            WORD(plane_register(bank)+COLOR)=frame.color;
        }
        WORD(bank+SCALER)=1;
        forced[s].paused=0;
        forced[s].whole.address=0;
        __asm__ volatile("dsb sy" ::: "memory");
        read_registers(bank,t->after);
        ++t->written;
    }
    if (frame.step==LOAD(state.step) && LOAD(view->zoomed)==frame.step) STORE(view->confirmed,frame.step);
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

/* With the first factor. Open Gate has copied the same native functions long
 * before that, when the module started. A busy installer is asked again in the
 * next pass. */
static int hooks_ready(void)
{
    if (!code_known()) return 0;
    int ready=1;
    for (u32 i=0;i<ZOOM_SITES;++i) {
        if (state.hooks[i]==Z72_INLINE_BUSY)
            state.hooks[i]=z72_inline_call_install_verified(&same_target_sites[i],(u32)frame_submit);
        if (state.hooks[i]!=Z72_INLINE_READY && i<ZOOM_SITES-1u) ready=0;
    }
    return ready;
}

static u32 source_number(u32 source)
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (source==(z72_crop_sources[i].width|((u32)z72_crop_sources[i].height<<16))) return i+1u;
    return 0;
}

static void refuse(u32 d,u32 step,u32 why)
{
    state.trials[d][step-1u].ended=why;
    __atomic_fetch_or(&refused[d],1u<<step,__ATOMIC_ACQ_REL);
    STORE(state.views[d].zoomed,0);
    STORE(state.views[d].confirmed,0);
}

/* GUI task. */
void tele_zoom_update(void)
{
    const u32 step=step_in_use();
    if (step!=LOAD(state.step)) choose(step);
    if (!step) {
        STORE(wanted,0);
        return;
    }
    const u32 output=z72_settled_output(),number=source_number(z72_xpan_live_source());
    const int live=zoomable();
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
    static u32 waited,watched,last_pass,trying,tried,before,started,attempts[ZOOM_DISPLAYS];
    const u32 now=clock_ms(),frames=LOAD(state.views[d].frames),pass=now-last_pass<PASS_MS ? now-last_pass : PASS_MS;
    const u32 choice=(LOAD(presses)<<1)|d;
    if (!live || !output || tried!=choice || now-last_pass>PASS_MS) before=frames;
    if ((tried^choice)>>1) attempts[ZOOM_LCD]=attempts[ZOOM_EVF]=0;
    last_pass=now;
    waited+=pass;
    trying+=pass;
    /* START_MS counts from the first frame. Live view needs time to come back. */
    if (frames==before && ready) started=trying;
    if (missing || !output || !live || LOAD(state.views[d].confirmed)==step || tried!=choice) {
        tried=choice;
        trying=0;
        started=0;
        STORE(stopped[d],0);
        /* A display that could not enlarge keeps the dark frame until it can. */
        if (LOAD(state.views[d].confirmed)==step) {
            STORE(failed[d],0);
            attempts[d]=0;
        }
    } else if (LOAD(stopped[d])) {
        if (trying>NO_FRAMES_MS) {
            trying=0;
            started=0;
            STORE(stopped[d],0);
        }
    } else {
        /* Our frames reach the display, but in their own size, in its first
         * corner. Whatever the reason: show the whole picture instead. The
         * frames tell the time: this task may run less often than PASS_MS. */
        const u32 last=LOAD(state.trials[d][step-1u].last),first=LOAD(began[d]);
        const int small=ready && LOAD(state.views[d].zoomed)==step && (int)(last-first)>(int)START_MS &&
            (int)(now-last)<(int)START_MS && LOAD(refreshed[d])-LOAD(seen[d])>=SEEN_REFRESHES;
        if (small || trying-started>START_MS || trying>NO_FRAMES_MS) STORE(failed[d],1);
        if (small) {
            trying=0;
            started=0;
            STORE(stopped[d],1);
            if (++attempts[d]>=MOST_ATTEMPTS && !refuses(d,step)) refuse(d,step,ZOOM_NOT_SHOWN);
        }
    }
    /* Until its first frame, the counts are those of an earlier choice. */
    if (LOAD(made_for[d])!=LOAD(wanted)) {
        watched=frames;
        waited=0;
        return;
    }
    struct zoom_trial *t=&state.trials[d][step-1u];
    if (frames!=watched || !ready || !output || !live || !t->zoomed || t->zoomed>=PROVEN_FRAMES || !z72_photo_capture_idle()) {
        watched=frames;
        waited=0;
    } else if (waited>NO_FRAMES_MS && !refuses(d,step)) {
        refuse(d,step,ZOOM_NO_FRAMES);
    }
}

u32 tele_zoom_crop(void)
{
    const u32 area=z72_xpan_capture_area();
    if (WORD(MOVIE) || !source_number(z72_xpan_live_source())) return ZOOM_OFF;
    return area==Z72_VIEW_TELE_1_4 ? ZOOM_1_4 : area==Z72_VIEW_TELE_2_0 ? ZOOM_2_0 : ZOOM_OFF;
}

/* With the crop, this is true at once, or the dark frame would flash. */
int tele_zoom_running(void)
{
    const u32 output=z72_settled_output(),step=step_in_use();
    if (!step || !output || WORD(MOVIE) || z72_xpan_capture_area()!=area_of(step)) return 0;
    const u32 d=display_of(output);
    return LOAD(state.views[d].confirmed)==step || (!refuses(d,step) && !LOAD(failed[d]));
}

int tele_zoom_cropped(u32 size)
{
    for (u32 d=0;d<ZOOM_DISPLAYS;++d)
        for (u32 i=0;i<2u;++i)
            if (plans[d][i].ratio && plans[d][i].shown.size==(size&SIZE_BITS)) return 1;
    return 0;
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
