/* SPDX-License-Identifier: MIT */
/* Frame timing logger: a measurement build, not a camera feature.
 *
 * It records, with Nikon's microsecond clock, every shutter edge and every
 * photo pipeline event seen at six existing hook points while a burst is in
 * progress, and reports them through Setup Menu > Export log. It changes no
 * setting and passes every event on to Nikon's handler unchanged.
 *
 * The RAW and photo notices, the capture stream and the card writer are also
 * hooked by shutter sound and pre-capture, so this file is only built into
 * the dedicated frame timing module (build_modules.py --frame-timing).
 *
 * With --burst-period MS the same module also carries the burst period test
 * (burst_period.c): every call of Nikon's interval function is recorded as
 * source 'period', and each burst line adds Nikon's release state words. */
#include "features.h"
#include "diagnostics.h"
#include "photo_capture_hooks.h"
#include "photo_capture_state.h"
#include "shutter_input.h"
#ifdef Z72_BURST_PERIOD_MS
#include "burst_period.h"
#endif

typedef z72_u32 u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define WORD(a) (*(volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)

enum {
    /* Same slots and checks as shutter_sound/audio.c and pre_capture/capture.c. */
    PHOTO_NOTIFY_SLOT=0xb1864d5cu, PHOTO_NOTIFY_NATIVE=0x10321a4du,
    RAW_NOTIFY_SLOT=0xb1887e80u, RAW_NOTIFY_RETURN=0x10230058u,
    STREAM_SLOT=0xb18695b8u, STREAM_NATIVE=0x103b9849u,
    CARD_SLOT=0xb23af25cu, CARD_NATIVE=0x102c109fu,
    US_CLOCK=0x103a30f1u, DRIVE_MODE_NATIVE=0x104d1e8bu, /* 0x8019 is C H extended */
    HALF_DOWN=0x1022aa83u, HALF_UP=0x1022a9edu, FULL_DOWN=0x1022aa5du, FULL_UP=0x1022aa25u,
    AFON_DOWN=0x1022d0a7u, AFON_UP=0x1022d08fu,
    PROPERTY_PERIOD_US=250000u, SESSION_TAIL_US=5000000u
};
#ifdef Z72_BURST_PERIOD_MS
/* Release state (literal at 0x1022B84C, read by 0x1022B520): period of the
 * selected index at +0x48, clamped index (byte) at +0x4c, its period at +0x50. */
enum { RELEASE_STATE=0xb23f7e64u };
#endif

enum source {
    SRC_SHUTTER=1, SRC_PHOTO, SRC_RAW, SRC_STREAM, SRC_FILE, SRC_IMAGE, SRC_CARD_PEER,
    SRC_CARD_IN, SRC_CARD_OUT,
#ifdef Z72_BURST_PERIOD_MS
    SRC_PERIOD,
#endif
    SRC_COUNT
};
static const char source_name[SRC_COUNT][8]={
    "", "shutter", "photo", "raw", "stream", "file", "image", "peer", "card_in", "card_out",
#ifdef Z72_BURST_PERIOD_MS
    "period",
#endif
};

enum { HOOK_PHOTO=1u, HOOK_RAW=2u, HOOK_STREAM=4u, HOOK_CARD=8u, HOOK_SHUTTER=16u };

/* Each record is claimed with one atomic add and published by its commit word
 * last, so the export only reads complete records. The ring never wraps: once
 * full it counts what it dropped. Power-cycle to start a new session. */
#ifndef Z72_FRAME_TIMING_RECORDS
#define Z72_FRAME_TIMING_RECORDS 49152u
#endif
enum { CAPACITY=Z72_FRAME_TIMING_RECORDS, MAX_BURSTS=256, PROPERTIES=7, SUMMARY_KEYS=48 };

struct record { u32 commit,t,event,arg,aux; u16 burst; u8 src,spare; };
static struct record ring[CAPACITY];
static u32 head,dropped,hooks;

/* Written only by the shutter input task. */
static u32 burst,full_down,half_down,afon_down,last_up;
/* Written only by the GUI task; copied at a burst's first full press. */
static const u32 property_id[PROPERTIES]={
    Z72_PHOTO_RELEASE_MODE, Z72_PHOTO_CONTINUOUS_MODE, Z72_PHOTO_SILENT,
    Z72_PHOTO_SELF_TIMER, 0x1106u /* AF activation */, 0x056du /* VR mode */,
    0 /* drive mode, from its own getter */
};
static const char *const property_name[PROPERTIES]={
    "release_mode","continuous_mode","silent","self_timer","af_activation","vr_mode","drive_mode"
};
static u32 property_value[PROPERTIES],property_time;
#ifdef Z72_BURST_PERIOD_MS
/* Release state words at the full press [0] and at its release [1]. */
struct release_state { u32 period,index,clamped; };
static struct burst_info { u32 start,properties[PROPERTIES]; struct release_state state[2]; } bursts[MAX_BURSTS];

static struct release_state release_state(void)
{
    /* Plain loads of three aligned RAM fields; nothing is written. */
    return (struct release_state){WORD(RELEASE_STATE+0x48u),*(volatile u8 *)(RELEASE_STATE+0x4cu),
                                  WORD(RELEASE_STATE+0x50u)};
}
#else
static struct burst_info { u32 start,properties[PROPERTIES]; } bursts[MAX_BURSTS];
#endif

static u32 now_us(void)
{
    unsigned long long stamp;
    CALL(US_CLOCK,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

static int session_active(u32 t)
{
    return LOAD(full_down) || LOAD(half_down) || LOAD(afon_down) ||
           (LOAD(last_up) && t-LOAD(last_up)<SESSION_TAIL_US);
}

static void record(enum source src,u32 t,u32 event,u32 arg,u32 aux)
{
    u32 i=__atomic_fetch_add(&head,1u,__ATOMIC_RELAXED);
    if (i>=CAPACITY) {
        __atomic_fetch_add(&dropped,1u,__ATOMIC_RELAXED);
        return;
    }
    struct record *r=&ring[i];
    r->t=t; r->event=event; r->arg=arg; r->aux=aux;
    r->burst=(u16)LOAD(burst); r->src=(u8)src; r->spare=0;
    STORE(r->commit,i+1u);
}

static void observe(enum source src,u32 event,u32 arg,u32 aux)
{
    u32 t=now_us();
    if (session_active(t)) record(src,t,event,arg,aux);
}

static void shutter(u32 callback)
{
    u32 t=now_us();
    if (callback==FULL_DOWN && !full_down) {
        u32 b=burst+1u;
        if (b<MAX_BURSTS) {
            bursts[b].start=t;
            for (u32 i=0;i<PROPERTIES;++i) bursts[b].properties[i]=LOAD(property_value[i]);
#ifdef Z72_BURST_PERIOD_MS
            bursts[b].state[0]=release_state();
#endif
        }
        STORE(burst,b);
        STORE(full_down,1u);
    } else if (callback==FULL_UP) {
#ifdef Z72_BURST_PERIOD_MS
        if (full_down && burst<MAX_BURSTS) bursts[burst].state[1]=release_state();
#endif
        STORE(full_down,0u);
        STORE(last_up,t|1u);
    } else if (callback==HALF_DOWN) STORE(half_down,1u);
    else if (callback==HALF_UP) { STORE(half_down,0u); STORE(last_up,t|1u); }
    else if (callback==AFON_DOWN) STORE(afon_down,1u);
    else if (callback==AFON_UP) { STORE(afon_down,0u); STORE(last_up,t|1u); }
    record(SRC_SHUTTER,t,callback,0,0);
}

static u32 photo_notify(u32 event,u32 argument,u32 a2,u32 a3)
{
    observe(SRC_PHOTO,event,argument,(u32)__builtin_return_address(0));
    return CALL(PHOTO_NOTIFY_NATIVE,u32,u32,u32,u32,u32)(event,argument,a2,a3);
}

static u32 raw_notify(u32 event,u32 argument,u32 a2,u32 a3)
{
    observe(SRC_RAW,event,argument,(u32)__builtin_return_address(0));
    return CALL(PHOTO_NOTIFY_NATIVE,u32,u32,u32,u32,u32)(event,argument,a2,a3);
}

static void stream_event(u32 event,u32 argument)
{
    observe(SRC_STREAM,event,argument,0);
    CALL(STREAM_NATIVE,void,u32,u32)(event,argument);
}

static void card_dispatch(u32 flags)
{
    observe(SRC_CARD_IN,flags,0,0);
    CALL(CARD_NATIVE,void,u32)(flags);
    observe(SRC_CARD_OUT,flags,0,0);
}

static u32 file_before(u32 event,u32 argument)
{
    observe(SRC_FILE,event,argument,0);
    return 0;
}

static u32 image_before(u32 event,u32 argument)
{
    /* 0x041f0002 carries the DCF ID in its first word (burst_playback/burst.c). */
    u32 id=0;
    if (event==0x041f0002u && !(argument&3u) && argument>=0xb1800000u && argument<=0xb5f00000u-4u)
        id=*(const volatile u32 *)argument;
    observe(SRC_IMAGE,event,argument,id);
    return 0;
}

static void card_peer(u32 event,u32 packet)
{
    observe(SRC_CARD_PEER,event,packet,0);
}

#ifdef Z72_BURST_PERIOD_MS
/* Called on whichever task asks for the period; same gating as the hooks. */
void z72_frame_timing_period(u32 caller,u32 index,u32 nikon_ms,u32 returned_ms)
{
    observe(SRC_PERIOD,caller,index,(nikon_ms<<16)|(returned_ms&0xffffu));
}
#endif

/* Settings are read on the GUI task, outside a burst, a few times a second. */
static void update(void)
{
    u32 t=now_us();
    if (session_active(t) || t-property_time<PROPERTY_PERIOD_US || z72_photo_powering_off()) return;
    property_time=t;
#ifdef Z72_BURST_PERIOD_MS
    z72_burst_period_install(); /* Only retries if the startup attempt was busy. */
#endif
    for (u32 i=0;i<PROPERTIES;++i)
        STORE(property_value[i],property_id[i] ? z72_photo_property(property_id[i]) :
                                                 CALL(DRIVE_MODE_NATIVE,u32,void)());
}

static int photo_slot_ready(void)
{
    return WORD(PHOTO_NOTIFY_SLOT)==PHOTO_NOTIFY_NATIVE && WORD(PHOTO_NOTIFY_NATIVE-1u)==0x4ff0e92du;
}

static int raw_slot_ready(void)
{
    return WORD(RAW_NOTIFY_SLOT)==PHOTO_NOTIFY_NATIVE && WORD(RAW_NOTIFY_RETURN-4u)==0x47904669u;
}

static int prepare(void)
{
    /* Only the shutter edges are required. A slot that does not hold its
     * native handler is left alone and reported as missing in the log. */
    return z72_shutter_input_ready();
}

static void install(void)
{
    u32 installed=0;
    int photo=photo_slot_ready(),raw=raw_slot_ready();
    int stream=WORD(STREAM_SLOT)==STREAM_NATIVE,card=WORD(CARD_SLOT)==CARD_NATIVE;
    if (z72_shutter_input_install()) installed|=HOOK_SHUTTER;
    __asm__ volatile("dmb sy" ::: "memory");
    if (photo) { WORD(PHOTO_NOTIFY_SLOT)=(u32)photo_notify; installed|=HOOK_PHOTO; }
    if (raw) { WORD(RAW_NOTIFY_SLOT)=(u32)raw_notify; installed|=HOOK_RAW; }
    if (stream) { WORD(STREAM_SLOT)=(u32)stream_event; installed|=HOOK_STREAM; }
    if (card) { WORD(CARD_SLOT)=(u32)card_dispatch; installed|=HOOK_CARD; }
    STORE(hooks,installed);
#ifdef Z72_BURST_PERIOD_MS
    z72_burst_period_install();
#endif
}

/* ---- Export: formatting only, on the manual export path. ---- */

static char *put_text(char *p,const char *s) { while (*s) *p++=*s++; return p; }

static char *put_dec(char *p,u32 v)
{
    char digits[10];
    u32 n=0;
    do { digits[n++]=(char)('0'+v%10u); v/=10u; } while (v);
    while (n) *p++=digits[--n];
    return p;
}

static char *put_hex(char *p,u32 v)
{
    for (int shift=28;shift>=0;shift-=4) *p++="0123456789abcdef"[(v>>shift)&15u];
    return p;
}

struct summary { u32 src,event,count,first,last,min_dt,max_dt,sum_dt; };

/* The Cortex-A9 has no divide instruction and the module links no runtime. */
static u32 divide(u32 n,u32 d)
{
    u32 q=0,r=0;
    for (int bit=31;bit>=0;--bit) {
        r=(r<<1)|((n>>bit)&1u);
        if (r>=d) { r-=d; q|=1u<<bit; }
    }
    return q;
}

static void summarize(struct z72_diagnostic_log *log,u32 b,u32 records)
{
    static struct summary keys[SUMMARY_KEYS];
    u32 used=0,card_busy=0,card_in=0,card_open=0,overflow=0;
    for (u32 i=0;i<records;++i) {
        const struct record *r=&ring[i];
        if (LOAD(r->commit)!=i+1u || r->burst!=b) continue;
        /* A half-press or AF-ON before the next burst still carries this
         * burst's number; the raw lines keep every edge. */
        if (r->src==SRC_SHUTTER && r->event!=FULL_DOWN && r->event!=FULL_UP) continue;
        if (r->src==SRC_CARD_IN) { card_in=r->t; card_open=1; continue; }
        if (r->src==SRC_CARD_OUT) {
            if (card_open) card_busy+=r->t-card_in;
            card_open=0;
            continue;
        }
        u32 k=0;
        while (k<used && (keys[k].src!=r->src || keys[k].event!=r->event)) ++k;
        if (k==used) {
            if (used==SUMMARY_KEYS) { ++overflow; continue; }
            keys[used++]=(struct summary){r->src,r->event,0,r->t,r->t,0xffffffffu,0,0};
        }
        struct summary *s=&keys[k];
        if (s->count) {
            u32 dt=r->t-s->last;
            if (dt<s->min_dt) s->min_dt=dt;
            if (dt>s->max_dt) s->max_dt=dt;
            s->sum_dt+=dt;
        }
        s->last=r->t;
        ++s->count;
    }
    /* Worst case: the burst line with every number at ten digits is under 230
     * bytes, under 370 with the release state words. */
#ifdef Z72_BURST_PERIOD_MS
    char key[24],value[448];
#else
    char key[24],value[320];
#endif
    char *p=put_dec(put_text(key,"burst"),b);
    *p=0;
    p=put_text(value,"start_us=");
    p=put_dec(p,bursts[b].start);
    for (u32 i=0;i<PROPERTIES;++i) {
        p=put_text(put_text(put_text(p," "),property_name[i]),"=");
        p=put_dec(p,bursts[b].properties[i]);
    }
#ifdef Z72_BURST_PERIOD_MS
    static const char *const state_name[2]={" press_"," release_"};
    for (u32 i=0;i<2;++i) {
        const struct release_state *s=&bursts[b].state[i];
        p=put_dec(put_text(put_text(p,state_name[i]),"period_ms="),s->period);
        p=put_dec(put_text(put_text(p,state_name[i]),"index="),s->index);
        p=put_dec(put_text(put_text(p,state_name[i]),"clamped_ms="),s->clamped);
    }
#endif
    p=put_dec(put_text(p," card_busy_us="),card_busy);
    p=put_dec(put_text(p," key_overflow="),overflow);
    *p=0;
    z72_diagnostics_text(log,key,value);
    for (u32 k=0;k<used;++k) {
        const struct summary *s=&keys[k];
        p=put_text(value,source_name[s->src]);
        p=put_hex(put_text(p,":"),s->event);
        p=put_dec(put_text(p," n="),s->count);
        p=put_dec(put_text(p," first_us="),s->first-bursts[b].start);
        p=put_dec(put_text(p," span_us="),s->last-s->first);
        if (s->count>1) {
            p=put_dec(put_text(p," mean_us="),divide(s->sum_dt,s->count-1u));
            p=put_dec(put_text(p," min_us="),s->min_dt);
            p=put_dec(put_text(p," max_us="),s->max_dt);
        }
        *p=0;
        z72_diagnostics_text(log,"k",value);
    }
}

static void collect(struct z72_diagnostic_log *log)
{
    u32 claimed=LOAD(head),records=claimed<CAPACITY ? claimed : CAPACITY,bursts_seen=LOAD(burst);
    u32 installed=LOAD(hooks);
    z72_diagnostics_u32(log,"format",1);
    z72_diagnostics_text(log,"hook_photo",installed&HOOK_PHOTO ? "on" : "missing");
    z72_diagnostics_text(log,"hook_raw",installed&HOOK_RAW ? "on" : "missing");
    z72_diagnostics_text(log,"hook_stream",installed&HOOK_STREAM ? "on" : "missing");
    z72_diagnostics_text(log,"hook_card",installed&HOOK_CARD ? "on" : "missing");
    z72_diagnostics_text(log,"hook_shutter",installed&HOOK_SHUTTER ? "on" : "missing");
#ifdef Z72_BURST_PERIOD_MS
    static const char *const period_status[3]={"missing","on","mismatch"};
    enum z72_burst_period_status period=z72_burst_period_status();
    z72_diagnostics_text(log,"hook_period",period_status[period<=Z72_BURST_PERIOD_MISMATCH ? period : 0]);
    z72_diagnostics_u32(log,"burst_period_target_ms",Z72_BURST_PERIOD_MS);
    z72_diagnostics_text(log,"burst_period_case",
                         "index 9 (C H extended, 12-bit, Single-point, not silent): Nikon 100 ms");
#endif
    z72_diagnostics_u32(log,"records",records);
    z72_diagnostics_u32(log,"capacity",CAPACITY);
    z72_diagnostics_u32(log,"dropped",LOAD(dropped));
    z72_diagnostics_u32(log,"bursts",bursts_seen);
    for (u32 b=1;b<=bursts_seen && b<MAX_BURSTS;++b) summarize(log,b,records);
    /* Raw records: t_us,source,event,argument,aux,burst. */
    char value[64];
    for (u32 i=0;i<records;++i) {
        const struct record *r=&ring[i];
        if (LOAD(r->commit)!=i+1u) continue;
        char *p=put_dec(value,r->t);
        p=put_text(put_text(p,","),source_name[r->src<SRC_COUNT ? r->src : 0]);
        p=put_hex(put_text(p,","),r->event);
        p=put_hex(put_text(p,","),r->arg);
        p=put_hex(put_text(p,","),r->aux);
        p=put_dec(put_text(p,","),r->burst);
        *p=0;
        z72_diagnostics_text(log,"r",value);
    }
}

static const struct z72_photo_capture_events events={
    .notices={[Z72_PHOTO_FILE_NOTICE]={file_before,0},[Z72_PHOTO_IMAGE_NOTICE]={image_before,0}}
};
static const struct z72_diagnostics_source diagnostics={"frame_timing",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_frame_timing={
    .prepare_hooks=prepare,.install_hooks=install,.observe_shutter=shutter,.update_live=update,
    .photo_events=&events,.before_card_peer=card_peer,.diagnostics=&diagnostics
};
