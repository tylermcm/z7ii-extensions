/* SPDX-License-Identifier: MIT */
/* C 1.70-r5. Borrow the recorder's NV12 surface only during graph handoff. */
#include "features.h"
#include "c_series.h"
#include "shutter_input.h"
#include "raw_input.h"
#include "host_version.h"
#include "native_task.h"
#include "photo_capture_state.h"
#include "work_buffer.h"

typedef z72_u32 u32;
#include "jpeg.h"
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)
#include "card_read.h"
#include "af_mode.h"
#include "photo_af.h"
#include "diagnostics.h"
#include "movie_timing.h"
extern const struct z72_feature z72_c_series;
static u32 series_on;
enum { SLOT=0xb186488cu, NATIVE=0x103cdb15u,
       THUMB_SLOT=21632 };
enum { IDLE, ARMED, ENCODING, SAVE, PENDING };
/* The first cache line of every JPEG slot is outside both DMA spans.
 * Store the per-frame index there, so capacity is measured in bytes. */
struct apex_value { short scale; unsigned short reserved; int value; };
struct exposure {
    struct apex_value tv,av,sv;
    u32 focal_tenths;
};
struct frame { u32 stamp,next,offset,bytes; struct exposure exposure; };
_Static_assert(sizeof(struct frame)<=64,"frame index overlaps JPEG");
static struct z72_buffer arena;
static u32 arena_bytes;
static u32 last_seq;
static u32 state,count,saved,stop,used,started,error,drive;
static u32 last_count,last_saved,last_error,last_pool,last_used;
struct burst_mode { u32 fps,format[3]; };
static const struct burst_mode modes[]={
    {30,{1,4,0}}, {60,{1,2,0}}, {120,{1,0,0}}
};
static const struct burst_mode *mode=&modes[0];
/* selected requests a live session. request is published only at full press.
 * Neither the half press nor unrequested frames start an exposure. */
static u32 selected,ready_at,last_frame,request,pressed_at;
enum { READY_TIMEOUT=30000000u, START_TIMEOUT=3500000u };
static u32 stop_sent,restore_photo,rec_owned,enabled,held;
#include "movie.h"
enum { JPEG_LIMIT=5u<<20, HEADER=589 };
static u32 completed,quant;
struct job {
    u32 params[40],options[6],links[3];
    void (*done)(u32,u32);
    u32 opcode,work,port;
    u32 terminal;
};
static struct job job;
static u32 now(void);

/* C 1.70 native remote sessions, also used by the two body-side
 * clients at 0x107659a8 and 0x10766198. Never request a still release. */
static void rec_changed(u32 event,const void *arg)
{
    (void)event;(void)arg; /* close_movie owns completion, not the early stop notice. */
}

static void wait_ms(u32 ms) { CALL(0x103dc539u,void,u32)(ms); }

static int start_local(void)
{
    if (!movie_mode() || z72_photo_powering_off() || BYTE(0xb186935eu)!=2 ||
        BYTE(0xb1869361u) || BYTE(0xb1811788u) || BYTE(0xb181176cu)) return 15;
    for (u32 i=0;i<100 && CALL(0x103bb5f7u,u32,void)();++i) wait_ms(5);
    if (z72_photo_powering_off() || CALL(0x103bb5f7u,u32,void)()) return 18;
    started=now();
    if (CALL(0x103ba625u,u32,u32)((u32)rec_changed)) return 19;
    rec_owned=1;
    return 0;
}

static u32 now(void)
{
    unsigned long long stamp;
    CALL(0x103a30f1u,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

static int transition(u32 from,u32 to)
{
    return __atomic_compare_exchange_n(&state,&from,to,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

#include "dcf.h"

#include "fx_jpeg.h"
#include "jpeg_dcf.h"
#include "burst_pool.h"

static int ram(u32 p) { return !(p&3) && p>=0xb1800000u && p<=0xb7fff000u; }

static int validate(const struct surface *s)
{
    u32 width=1920,height=1080;
    if (s->format!=2 || s->stride<width || s->stride>width+512 || (s->stride&15) ||
        s->uv_stride!=s->stride || s->columns!=s->stride || s->rows!=((height+31u)&~31u) ||
        s->width!=width || s->height!=height || s->left+width>s->stride ||
        (s->left&15u) || s->top || (s->y&511u) || s->y<0x50700000u) return 0;
    u32 plane=s->rows*s->stride,gap=s->uv-s->y;
    if (gap<plane || gap-plane>65536u || (gap&63u)) return 0;
    u32 bytes=gap+plane/2;
    if (s->y>0xffffffffu-bytes) return 0;
    for (u32 i=s->y>>20;i<=(s->y+bytes-1)>>20;++i) {
        u32 attr=WORD(0xb2b74000u+4*i)^(i<<20);
        if (attr!=0x14422u && attr!=0x14426u) return 0;
    }
    return 1;
}

/* The native callback finishes before releasing the borrowed movie surface.
 * This is the non-allocating equivalent of 0x102b3362 and 0x102b3312. */
static u32 fx_source,fx_generation,fx_source_ok;

static void jpeg_done(u32 code,u32 port)
{
    (void)port;
    const u32 source=LOAD(fx_source);
    if (source) {
        STORE(fx_source_ok,z72_og_burst_source_valid(source,LOAD(fx_generation)));
    }
    STORE(job.terminal,code);
    CALL(0x103610cdu,void,u32 *,u32)(&completed,1);
}

static void submit(struct surface *s,u32 address)
{
    jpeg_params(0x102b3d15u,s,address,JPEG_LIMIT,quant,job.options,job.params);
    job.done=jpeg_done;
    job.opcode=0x42191801u;
    job.work=(u32)job.params;
    STORE(job.terminal,0);
    CALL(0x103c6709u,void,void *)(job.links);
}

static int valid_part(struct job *j,u32 limit)
{
    u32 n=j->params[18];
    if (LOAD(j->terminal)!=j->opcode || (j->params[16]&255) || n<640 || n>limit) return 0;
    unsigned char *out=(void *)j->params[7];
    invalidate(out,640);
    invalidate(out+((n-2)&~63u),((n+63u)&~63u)-((n-2)&~63u));
    return out[0]==255 && out[1]==216 && out[n-2]==255 && out[n-1]==217;
}

static int encode_surface(struct surface s,struct frame *f)
{
    if (!WORD(0xb180958cu) || !WORD(0xb1809590u) || !WORD(0xb1d52690u)) return 3;
    s.y+=s.left;s.uv+=s.left;s.left=0;
    unsigned char *a=bank+used+64;
    CALL(0x103610d3u,void,u32 *,u32)(&completed,1);
    submit(&s,(u32)a);
    u32 bits=0;
    CALL(0x103610dbu,void,u32 *,u32,u32 *)(&completed,1,&bits);
    if (!(bits&1) || !valid_part(&job,JPEG_LIMIT)) return 4;
    f->offset=used;
    f->bytes=job.params[18];
    used+=(f->bytes+127u)&~63u;
    return 0;
}

static int encode(u32 task,struct frame *f)
{
    u32 desc=WORD(task+0xa8);
    if (!ram(desc)) return 1;
    struct surface s=*(const struct surface *)(desc+0x18);
    if (!validate(&s) || WORD(0xb1f5995cu)!=mode->fps*1000u || WORD(0xb1f59960u)!=1001) return 2;
    return encode_surface(s,f);
}

enum { FX_INPUT_SLOTS=4u };
static struct fx_input {
    u32 y,uv,seq,generation,stamp;
} fx_inputs[FX_INPUT_SLOTS];
static u32 fx_write,fx_read;
static u32 fx_input_event;
static u32 fx_prime_seq,fx_prime_count;
static void encode_fx_frame(struct fx_input input);

void z72_c_series_offer(u32 y,u32 uv,u32 pitch,u32 seq,u32 generation)
{
    const u32 current=LOAD(state);
    if (!LOAD(fx_scaled) || (current!=ARMED && current!=ENCODING) ||
        LOAD(mux)!=OPEN || pitch!=FX_PITCH || !seq) return;
    const u32 write=LOAD(fx_write);
    if (write-LOAD(fx_read)>=FX_INPUT_SLOTS) return;
    fx_inputs[write%FX_INPUT_SLOTS]=(struct fx_input){y,uv,seq,generation,now()};
    STORE(fx_write,write+1u);
    CALL(0x103610cdu,void,u32 *,u32)(&fx_input_event,1u);
}

static void fx_consume_input(void)
{
    const u32 read=LOAD(fx_read);
    if (read==LOAD(fx_write)) return;
    const struct fx_input input=fx_inputs[read%FX_INPUT_SLOTS];
    STORE(fx_read,read+1u);
    /* This was a completed, non-writing bank at upload. Once the ISP
     * returns to it, the original pixels can never become valid again. */
    if (!z72_og_burst_source_valid(input.y,input.generation)) return;
    if (!LOAD(ready_at)) {
        /* Require two complete turns of consecutive native work items. */
        fx_prime_count=input.seq==fx_prime_seq+1u ? fx_prime_count+1u : 1u;
        fx_prime_seq=input.seq;
        if (fx_prime_count<2u*FX_INPUT_SLOTS) return;
    }
    encode_fx_frame(input);
}

static void fx_input_worker(void *arg)
{
    (void)arg;
    for (;;) {
        u32 bits=0;
        CALL(0x103610dbu,void,u32 *,u32,u32 *)(&fx_input_event,1u,&bits);
        CALL(0x103610d3u,void,u32 *,u32)(&fx_input_event,1u);
        while (LOAD(state)==ARMED && LOAD(fx_scaled)) {
            CALL(0x103610d3u,void,u32 *,u32)(&fx_input_event,1u);
            if (LOAD(fx_read)==LOAD(fx_write)) break;
            fx_consume_input();
        }
    }
}

static int fx_input_start(void)
{
    static u32 control[8],descriptor[7],ready;
    if (ready) return 1;
    const unsigned char *const original=z72_native_task_template();
    if ((int)fx_input_event<=0) CALL(0x10361083u,void,u32 *)(&fx_input_event);
    ready=!control[0] && (int)fx_input_event>0 && original &&
        z72_native_task_start(original,(void *)descriptor,control,fx_input_worker,2u);
    return ready;
}

static void encode_fx_frame(struct fx_input input)
{
    if (!LOAD(fx_scaled) || LOAD(state)!=ARMED ||
        LOAD(mux)!=OPEN) return;
    const u32 stamp=input.stamp,seq=input.seq;
    STORE(last_frame,stamp);
    if (!LOAD(ready_at)) STORE(ready_at,stamp ? stamp : 1u);
    if (!LOAD(request) || (int)(stamp-pressed_at)<0 || !transition(ARMED,ENCODING)) return;
    const u32 n=LOAD(count),at=used;
    if (!LOAD(selected) || (n && LOAD(stop)) || z72_photo_powering_off()) {
        STORE(state,SAVE);
        return;
    }
    struct frame frame={.stamp=stamp};
    const struct surface surface={2,FX_PITCH,FX_PITCH,FX_PITCH,FX_ROWS,
                                  FX_CODE_WIDTH,FX_CODE_HEIGHT,0,0,0,input.y,input.uv};
    if (n>=split && !leased()) error=46;
    else if (n && seq!=last_seq+1u) {
        error=22;
    } else {
        STORE(fx_generation,input.generation);
        STORE(fx_source_ok,0u);
        STORE(fx_source,input.y);
        error=encode_surface(surface,&frame);
        STORE(fx_source,0u);
        if (error) {
            STORE(state,SAVE);
            return;
        }
        /* jpeg_done runs after the last hardware read. The ISP may reuse
         * its bank while the consumer is waiting to resume. */
        if (!LOAD(fx_source_ok)) {
            used=at;
            error=22;
        }
    }
    if (!error) {
        sample_exposure(&frame.exposure);
        frame.next=used;
        *(struct frame *)(bank+at)=frame;
        publish(bank+at,64);
        const u32 target=(jpeg_budget()+pool_size-2*JPEG_LIMIT)/10u/mode->fps;
        if (frame.bytes>target && quant<110) quant+=10;
        last_seq=seq;
        STORE(count,n+1);
    }
    STORE(state,error || LOAD(stop) || !advance_bank(n+1u) ? SAVE : ARMED);
}

static int valid_stream(u32 task)
{
    u32 desc=WORD(task+0xa8);
    if (!ram(desc)) return 0;
    return validate((const struct surface *)(desc+0x18)) &&
           WORD(0xb1f5995cu)==mode->fps*1000u && WORD(0xb1f59960u)==1001;
}

static u32 graph(u32 event,u32 task,u32 c,u32 d)
{
    u32 caller=(u32)__builtin_return_address(0)&~1u;
    if (!LOAD(fx_scaled) && event==0x041b0080u && caller==0x10269f6eu && ram(task) && BYTE(task+13)==BYTE(0xb1864834u) &&
        WORD(task+0x30) && LOAD(mux)==OPEN && LOAD(state)==ARMED) {
        /* Sample the request at handoff. A press arriving during validation
         * belongs to the next frame, never to a frame already in flight. */
        u32 shooting=LOAD(request);
        u32 stamp=now();
        if (!LOAD(ready_at) && !valid_stream(task)) {
            if (transition(ARMED,ENCODING)) {
                error=2;
                STORE(state,SAVE);
            }
            goto forward;
        }
        STORE(last_frame,stamp);
        if (!LOAD(ready_at)) STORE(ready_at,stamp ? stamp : 1u);
        if (!shooting || !transition(ARMED,ENCODING)) goto forward;
        u32 n=count;
        if (!LOAD(selected) || (n && LOAD(stop)) || z72_photo_powering_off()) STORE(state,SAVE);
        else {
            u32 at=used,seq=WORD(task+0x34);
            struct frame frame={.stamp=stamp};
            sample_exposure(&frame.exposure);
            error=n>=split && !leased() ? 46 : encode(task,&frame);
            if (!error) {
                frame.next=used;
                *(struct frame *)(bank+at)=frame;
                publish(bank+at,64);
                /* Retain the original compression target as a quality
                 * heuristic only. It never decides when to end a burst. */
                u32 bytes=64+frame.bytes;
                u32 target=(jpeg_budget()+pool_size-2*JPEG_LIMIT)/10u/mode->fps;
                if (bytes>target && quant<110) quant+=bytes>(2u<<20) ? 20 : 10;
                if (now()-stamp>65000u || (n && seq!=last_seq+1)) error=22;
                last_seq=seq;
                STORE(count,n+1);
            }
            STORE(state,error || LOAD(stop) || !advance_bank(n+1) ? SAVE : ARMED);
        }
    }
forward:
    return CALL(NATIVE,u32,u32,u32,u32,u32)(event,task,c,d);
}



/* The native movie-size setter at 0x104d03a4 submits exactly three
 * properties as a batch, even though the ROM table has a fourth entry. */
static const u32 format_keys[]={0xc01,0xc02,0xc03};
static u32 original[3],format_changed;
static u32 movie_focus,photo_focus;
/* C 1.70. The selector changes which ranges are legal, so snapshot both
 * banks before changing the frame rate and apply exposure in standby. */
enum { C_FOCUS,C_AREA,C_WIDE,C_AUTO,C_METER,C_EV,C_TV,C_AV,C_ISO,C_MAX_ISO,
       C_AUTO_ISO,C_WB,C_WB_LINK,C_SETTINGS };
static const struct { unsigned short photo,movie; } c_keys[C_SETTINGS]={
    [C_FOCUS]={0x56b,0xc29},[C_AREA]={0x56c,0xc2a},
    [C_WIDE]={0x58a,0xc3b},[C_AUTO]={0x58b,0xc3c},
    [C_METER]={0x52e,0xc28},[C_EV]={0x204,0x20b},
    [C_TV]={0x205,0x20c},[C_AV]={0x206,0x20d},
    [C_ISO]={0x208,0xc08},[C_MAX_ISO]={0x509,0xc06},[C_AUTO_ISO]={0x508,0xc07},
    [C_WB]={0x50f,0xc09},[C_WB_LINK]={0,0xc0a}
};
static u32 c_target[C_SETTINGS],c_saved[C_SETTINGS],c_borrowed;

int z72_c_photo_settings(void) { return LOAD(c_borrowed); }

static int c_write_wb(u32 wb,u32 linked)
{
    /* The stock "same as photo" setter at 0x1077D89C submits both words. */
    const u32 keys[]={0xc09,0xc0a},values[]={wb,linked};
    if (z72_photo_property(keys[0])==wb && z72_photo_property(keys[1])==linked) return 1;
    return !z72_photo_powering_off() &&
        !CALL(0x106342f1u,u32,const u32 *,const u32 *,u32)(keys,values,2) &&
        z72_photo_property(keys[0])==wb && z72_photo_property(keys[1])==linked;
}

static int c_write(u32 i,u32 value)
{
    const u32 key=c_keys[i].movie;
    if (z72_photo_property(key)==value) return 1;
    if (z72_photo_powering_off()) return 0;
    return i<=C_AUTO ? z72_af_write(key,value) : z72_photo_set_property(key,value);
}

static int c_save_settings(void)
{
    for (u32 i=0;i<C_SETTINGS;++i) {
        c_saved[i]=z72_photo_property(c_keys[i].movie);
        c_target[i]=i==C_WB_LINK ? 1u : z72_photo_property(c_keys[i].photo);
    }
    photo_focus=c_target[C_FOCUS];
    movie_focus=c_saved[C_FOCUS];
    if (photo_focus>Z72_AF_CONTINUOUS ||
        (movie_focus>Z72_AF_CONTINUOUS && movie_focus!=Z72_AF_FULL_TIME) ||
        c_target[C_AUTO_ISO]>1 || c_saved[C_AUTO_ISO]>1 || c_saved[C_WB_LINK]>1) return 0;
    /* Pinpoint and dynamic-area AF have no native movie row. */
    if (c_target[C_AREA]==0 || c_target[C_AREA]==2) c_target[C_AREA]=1;
    if (c_target[C_AREA]!=4) c_target[C_WIDE]=c_saved[C_WIDE];
    if (c_target[C_AREA]!=6) c_target[C_AUTO]=c_saved[C_AUTO];
    /* Spot metering is absent from the movie table at 0x119E8FC8. */
    if (c_target[C_METER]==2) c_target[C_METER]=0;
    STORE(c_borrowed,1);
    for (u32 i=C_FOCUS;i<=C_AUTO;++i)
        if (!c_write(i,c_target[i])) return 0;
    return c_write_wb(c_target[C_WB],1);
}

static int c_apply_exposure(void)
{
    const u32 program=z72_photo_property(0x1623);
    const int manual=program==0x20;
    for (u32 i=C_METER;i<=C_AUTO_ISO;++i) {
        if (!manual && (i==C_TV || i==C_ISO || i==C_AUTO_ISO ||
                        (i==C_AV && program!=0x1f))) continue;
        if (i==C_MAX_ISO && manual && !c_target[C_AUTO_ISO]) continue;
        const u32 key=c_keys[i].movie;
        u32 value=c_target[i];
        /* Same signed exposure units in both banks. Only round numeric
         * settings, using the new frame rate's native list of choices. */
        if (i>=C_EV && i<=C_MAX_ISO && !CALL(0x10634325u,int,u32,u32)(key,value))
            value=CALL(0x10634339u,u32,u32,u32)(key,value);
        if (!c_write(i,value)) return 0;
        c_target[i]=value;
    }
    return 1;
}

static int c_restore_settings(void)
{
    if (!LOAD(c_borrowed)) return 1;
    int ok=1;
    for (u32 i=0;i<C_WB;++i)
        if (!c_write(i,c_saved[i])) ok=0;
    if (!c_write_wb(c_saved[C_WB],c_saved[C_WB_LINK])) ok=0;
    STORE(c_borrowed,0);
    return ok;
}

static int owns(void) { return LOAD(state)!=IDLE; }
static int free_camera(void)
{
    return !z72_photo_capture_owned(&z72_c_series) && !z72_movie_capture_owned();
}


static int format_matches(const u32 *values)
{
    for (u32 i=0;i<3;++i)
        if (z72_photo_property(format_keys[i])!=values[i]) return 0;
    return 1;
}

static int set_format(const u32 *values)
{
    return !z72_photo_powering_off() &&
           !CALL(0x106342f1u,u32,const u32 *,const u32 *,u32)(format_keys,values,3) &&
           format_matches(values);
}

static int photo_ready(void)
{
    u32 m=BYTE(0xb1824f0cu),p=BYTE(0xb1828174u);
    return !WORD(0xb25519b8u) && BYTE(0xb1864834u)==2 && !z72_photo_powering_off() && !WORD(0xb18698e8u) &&
           !BYTE(0xb1821b18u) && !(m>=1 && m<=3) && !(p>=1 && p<=3) &&
           !BYTE(0xb202c016u) && !BYTE(0xb202c017u) && z72_photo_capture_idle() &&
           !BYTE(0xb1811788u) && !BYTE(0xb181176cu) && z72_photo_property(4)==0;
}

static int video_standby(u32 source)
{
    if (mode->fps==120) return source==0x0f;
    return source==0x1du;
}

#include "c120_completion.h"

static int prepare_video(void)
{
    if (!install_c120_completion()) return 58;
    if (!photo_ready()) return 12;
    u32 expected=NATIVE;
    if (!__atomic_compare_exchange_n(&WORD(SLOT),&expected,(u32)graph,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return 13;
    if (!completed) CALL(0x10361083u,void,u32 *)(&completed);
    if ((int)completed<=0) return 56;
    /* Other features and the translated menus share private memory.
     * Always leave space for one worst-case frame and its thumbnail. */
    const int fx=mode->fps!=120;
    if (fx && !fx_input_start()) return 56;
    const u32 reserved=fx ? 10u<<20 : 0;
    const u32 minimum=fx ? 6u<<20 : 12u<<20;
    for (arena_bytes=34u<<20;arena_bytes>=minimum;arena_bytes-=2u<<20)
        if (z72_buffer_acquire_local(&arena,arena_bytes,4096,reserved)) break;
    if (fx && !arena.data) {
        arena_bytes=minimum;
        z72_buffer_acquire_local(&arena,arena_bytes,4096,0);
    }
    if (!arena.data) return 16;
    invalidate(arena.data,arena_bytes);
    if (!photo_ready()) return 12;
    for (u32 i=0;i<3;++i) original[i]=z72_photo_property(format_keys[i]);
    if (!c_save_settings()) return 47;
    if (fx) {
        original_movie_area=z72_photo_property(FX_MOVIE_AREA);
        movie_area_changed=original_movie_area!=4;
        if (movie_area_changed && !z72_photo_set_property(FX_MOVIE_AREA,4)) return 17;
    }
    format_changed=!format_matches(mode->format);
    if (format_changed && !set_format(mode->format)) return 17;
    restore_photo=1;
    if (!z72_photo_set_property(4,1)) return 12;
    for (u32 i=0;i<150;++i) {
        u32 source=BYTE(0xb1864834u);
        if (video_standby(source) && movie_mode()) break;
        wait_ms(10);
    }
    if (!LOAD(selected)) { STORE(state,SAVE);return 0; }
    if (!movie_mode() || !video_standby(BYTE(0xb1864834u))) return 13;
    if (!c_apply_exposure()) return 57;
    if (fx) {
        if (!z72_og_burst_start(mode->fps)) return 54;
        for (u32 i=0;i<250 && LOAD(selected) && !z72_og_burst_ready();++i) wait_ms(10);
        if (!LOAD(selected) || !z72_og_burst_ready()) return 54;
        STORE(fx_read,0);
        STORE(fx_write,0);
        fx_prime_seq=fx_prime_count=0u;
        STORE(fx_scaled,1);
    }
    if (!install_movie()) return 13;
    if (!start_clock()) return 39;
    if (z72_af_focus(Z72_AF_MOVIE)!=photo_focus || z72_af_area(Z72_AF_MOVIE)!=c_target[C_AREA]) return 47;
    borrow_pool();
    STORE(state,ARMED);
    return start_local();
}

static void leave_mode(void)
{
    STORE(selected,0);
    STORE(stop,1);
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (LOAD(state)==IDLE && LOAD(request) &&
            (!LOAD(selected) || now()-pressed_at>START_TIMEOUT)) {
            STORE(request,0);
            leave_mode();
        }
        /* Standby copies the photo AF area once, so it waits until a held button gives the area back. */
        if (LOAD(state)==IDLE && LOAD(selected) && (LOAD(request) || !z72_photo_af_temporary()) &&
            photo_ready() && free_camera() && transition(IDLE,PENDING)) {
            u32 choice=LOAD(enabled);
            if (!choice || choice>3 || !LOAD(selected)) {
                STORE(state,IDLE);
                continue;
            }
            mode=&modes[choice-1];
            count=saved=used=error=drive=stop_sent=restore_photo=format_changed=mux=0;
            quant=46;
            if (!LOAD(request)) pressed_at=now();
            int rc=prepare_video();
            if (rc) {
                error=rc;
                STORE(state,SAVE);
            }
        }
        if (LOAD(state)==ARMED) {
            u32 ready=LOAD(ready_at),shooting=LOAD(request),last=LOAD(last_frame),tick=now();
            int expired=ready && !shooting && tick-ready>READY_TIMEOUT;
            int stalled=ready ? tick-last>500000u : tick-started>START_TIMEOUT;
            if (shooting && !ready && tick-pressed_at>START_TIMEOUT) stalled=1;
            if (!LOAD(selected) || z72_photo_powering_off() || LOAD(mux)==CLOSED ||
                expired || stalled || (LOAD(stop) && LOAD(count))) {
                if (transition(ARMED,SAVE) && (expired || stalled || LOAD(mux)==CLOSED)) {
                    if (stalled && LOAD(selected)) error=6;
                    leave_mode();
                }
            }
        }
        if (LOAD(state)==SAVE && rec_owned && !stop_sent &&
            BYTE(0xb1869361u)==2 && BYTE(0xb1811788u)==1 && BYTE(0xb181176cu)==1) {
            stop_sent=1;
            if (CALL(0x103ba68fu,u32,void)()) error=20;
        }
        if (LOAD(state)==SAVE && LOAD(mux)!=OPEN &&
            (!rec_owned || (stop_sent || !BYTE(0xb1869361u))) &&
            !BYTE(0xb1811788u) && !BYTE(0xb181176cu)) {
            restore_movie();
            u32 own=(u32)graph;
            __atomic_compare_exchange_n(&WORD(SLOT),&own,NATIVE,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
            if (rec_owned) {
                for (u32 i=0;i<200 && BYTE(0xb1869361u);++i) wait_ms(5);
                rec_owned=0;
            }
            if (mode->fps!=120 && !z72_photo_powering_off()) {
                for (u32 i=0;i<160 && !z72_og_burst_retire();++i) wait_ms(10);
                if (!z72_og_burst_retire() && !error) error=55;
            }
            if (restore_photo && z72_photo_property(4)==1 && !z72_photo_powering_off()) {
                if (!z72_photo_set_property(4,0)) error=14;
                for (u32 i=0;i<150 && WORD(0xb25519b8u);++i) wait_ms(10);
                if (WORD(0xb25519b8u)) error=14;
            }
            /* The selector changes before the live pipeline does. In
             * particular, cancel has no card writes to hide that latency. */
            if (restore_photo && !z72_photo_powering_off()) {
                for (u32 i=0;i<150 && BYTE(0xb1864834u)!=2;++i) wait_ms(10);
                if (BYTE(0xb1864834u)!=2 || z72_photo_property(4)!=0) error=14;
            }
            if (format_changed && !format_matches(original) && !set_format(original)) error=14;
            if (movie_area_changed && !z72_photo_powering_off() &&
                !z72_photo_set_property(FX_MOVIE_AREA,original_movie_area)) error=14;
            movie_area_changed=0;
            if (!c_restore_settings()) error=47;
            if (count && !z72_photo_powering_off()) {
                drive=z72_data_drive();
                if (drive) {
                    u32 at=0;
                    while (saved<count) {
                        struct frame frame;
                        if (!load_frame(saved,at,&frame)) { error=46;break; }
                        at=frame.next;
                        frame_clock(frame.stamp);
                        u32 id=save_jpeg((char)drive,&frame);
                        if (!id) { if (!error) error=40;break; }
                        STORE(saved,saved+1);
                    }
                }
            }
            if (!error && (saved<count || (LOAD(selected) && LOAD(request) && !count))) error=count ? 7 : 6;
            if (count || error) {
                last_count=count;last_saved=saved;last_error=error;
                last_pool=pool_size;last_used=used;
            }
            return_pool();
            if (arena.data) z72_buffer_release(&arena);
            STORE(fx_scaled,0);
            if (error || z72_photo_powering_off()) leave_mode();
            STORE(ready_at,0);
            STORE(request,0);
            STORE(state,IDLE);
        }
        wait_ms(LOAD(state)==IDLE ? 20 : 5);
    }
}

static void begin(void)
{
    u32 phase=LOAD(state);
    if (LOAD(request) || !LOAD(selected) ||
        (phase!=IDLE && phase!=PENDING && phase!=ARMED)) return;
    pressed_at=now();
    STORE(stop,0);
    STORE(request,1);
}

static int shutter(u32 event)
{
    if (event==0x1022aa25u && LOAD(held)) {
        STORE(stop,1);
        STORE(held,0);
        return 1;
    }
    if (event!=0x1022aa5du) return 0;
    if (LOAD(held)) return 1;
    u32 choice=LOAD(enabled);
    if (!LOAD(series_on) || !choice || (WORD(0xb25519b8u) && LOAD(state)==IDLE)) return 0;
    if (LOAD(state)==IDLE && !free_camera()) return 0;
    /* Consume full press and release even when a previous burst is saving. */
    STORE(held,1);
    if (LOAD(state)!=IDLE || photo_ready()) {
        if (LOAD(state)==IDLE) STORE(selected,1);
        begin();
    }
    return 1;
}

#include "release.h"


/* Both rear keys need photo live view. Hold one press across recorder
 * shutdown and card writes, then deliver a matched native press/release. */
static void release_key(u32 packet)
{
    enum { PLAY=2u,RELEASE=0x08000000u };
    static u32 pending,since,mask;
    volatile u32 *group=(void *)(packet+0x18);
    if (!pending && LOAD(enabled) && (group[3]&(PLAY|RELEASE)) &&
        (LOAD(selected) || LOAD(state)!=IDLE)) {
        mask=(group[3]&PLAY) ? PLAY : RELEASE;
        leave_mode();
        since=now();
        pending=1;
    }
    if (!pending) return;
    u32 down=group[0]&mask;
    for (u32 i=0;i<5;++i) group[i]&=~mask;
    if (pending==1) {
        if (z72_photo_powering_off()) { pending=0;return; }
        if (LOAD(state)!=IDLE) { since=now();return; }
        if (now()-since>3500000u) { pending=0;return; }
        if (!photo_ready()) return;
        group[0]|=mask;group[2]|=mask;group[3]|=mask;
        pending=2;
    } else {
        group[1]|=mask;
        if (down) group[0]|=mask;
        else {
            group[2]|=mask;group[4]|=mask;
            pending=0;
        }
    }
}

static int install_capture(void)
{
    if (LOAD(release_ready)) return 1;
    static u32 control[8],descriptor[7];
    if (control[0]) return 0;
    const unsigned char *tmpl=z72_native_task_template();
    if (!tmpl || !z72_photo_capture_hooks_active() || !z72_shutter_input_install() ||
        z72_raw_input_install()!=Z72_INLINE_READY ||
        !z72_native_task_start(tmpl,(void *)descriptor,control,worker,1)) last_error=23;
    else if (!install_release()) last_error=24;
    return LOAD(release_ready);
}

#include "series_switch.h"

static void collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"ready",LOAD(release_ready));
    z72_diagnostics_u32(log,"choice",LOAD(enabled));
    z72_diagnostics_u32(log,"state",LOAD(state));
    z72_diagnostics_u32(log,"photo_focus",photo_focus);
    z72_diagnostics_u32(log,"movie_original",movie_focus);
    z72_diagnostics_u32(log,"error",last_error);
    z72_diagnostics_u32(log,"frames",last_count);
    z72_diagnostics_u32(log,"saved",last_saved);
    z72_diagnostics_u32(log,"local_bytes",arena_bytes);
    z72_diagnostics_u32(log,"pool_bytes",last_pool);
    z72_diagnostics_u32(log,"last_bank_bytes",last_used);
}
static const struct z72_diagnostics_source diagnostics={"c_series",collect};
__attribute__((visibility("hidden"))) const struct z72_feature z72_c_series={
    .consume_shutter=shutter,.resources=&resources,.setup=&photo_entry,.photo_events=&image_events,
    .owns_photo_capture=owns,.owns_movie_capture=owns,.observe_raw_input=release_key,
    .install_hooks=install,.diagnostics=&diagnostics
};
