/* SPDX-License-Identifier: MIT */
/* Top display histogram, MAIN half, camera test build only.
 *
 * With a stock top-display MCU the bytes written here are ignored: ex1840
 * neither validates nor draws the 44 always-zero snapshot bytes. So this
 * build checks, on the camera, only that the module can hook the
 * top-display send, fill spare bytes, request extra sends, and leave the
 * stock top display and the rest of the camera working. Everything it does
 * is counted for Setup > Export log. See docs/top-display-histogram-plan.md,
 * section 8.
 *
 * Hooks (both installed only while the menu row is not OFF, restored on OFF):
 *  A  0x10205532  BL 0x10205698 in the EX send 0x102054FE (dispatcher -> queue).
 *     Only the tag-4 snapshot {buf 0xB25DB134, len 0x70, route 1, tag 4} is
 *     changed: signature 'H','G',1 in 0x01..0x03 and 64 4-bit bins in 32 spare
 *     bytes, then Nikon's queue runs. Nothing else is touched; if any target
 *     byte is not zero (stock MAIN never writes them) the frame is left alone.
 *  B  0x106D0C3A  BL 0x1061D462 (send pass) at the end of the EX manager's
 *     event batch 0x106D0A52. On its own task, when a resend was requested,
 *     the top-display model (update hook 0x1077E90F, getter 0x1077EA01) is
 *     marked dirty, so Nikon's own send pass resends the current snapshot.
 * Requests post Nikon's update event (flag 0x40 on 0xB25D8720, as Nikon's
 * own setter 0x106CF611 does) from this module's task, at most Z72_TDH_RATE_HZ,
 * and only while fresh bins differ from the last bins sent: with no source
 * (menus, playback, standby, movie) nothing extra is sent. Hook B re-checks
 * capture state and skips the mark while Nikon's route-1 EX queue still holds
 * a descriptor: the queue keeps only the buffer pointer and the link task
 * copies 0xB25DB134 at transmit time, so a forced pack must not rewrite a
 * buffer that a pending descriptor still points to (plan section 8). */
#include "features.h"
#include "diagnostics.h"
#include "display_state.h"
#include "host_version.h"
#include "inline_call.h"
#include "native_task.h"
#include "photo_capture_state.h"
#include "tdh.h"

typedef z72_u32 u32;
typedef unsigned char u8;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)
#define COUNT(v) __atomic_fetch_add(&(v),1u,__ATOMIC_RELAXED)

#ifndef Z72_TDH_RATE_HZ
#define Z72_TDH_RATE_HZ 2
#endif
_Static_assert(Z72_TDH_RATE_HZ>=1 && Z72_TDH_RATE_HZ<=4, "forced sends: 1..4 Hz");

enum {
    SNAPSHOT=0xb25db134u, SNAPSHOT_BYTES=0x70u, SNAPSHOT_ROUTE=1u, SNAPSHOT_TAG=4u,
    EX_QUEUE=0x10205699u, EX_QUEUE_BUSY=0x10205633u, SEND_PASS=0x1061d463u, MODEL_SERVICE=0x1052e48du,
    TOP_UPDATE_HOOK=0x1077e90fu, TOP_GETTER=0x1077ea01u, MODEL_STRIDE=0x28u,
    EX_EVENTS=0xb25d8720u, EX_UPDATE_EVENT=0x40u, EVENT_SET=0x1061d3b7u,
    US_CLOCK=0x103a30f1u, SLEEP_MS=0x103dc539u, NATIVE_SAMPLES=0x1063d397u,
    SHOOTING_MODE=0xb25519b8u, DISPLAY_SNAPSHOT=0xb202be70u,
    FORCE_PERIOD_US=1000000u/Z72_TDH_RATE_HZ, PATTERN_PERIOD_US=250000u,
    LIVE_MAX_AGE_US=1500000u, PATTERN_MAX_AGE_US=1000000u,
    HH_FRESH_US=600000u, SAMPLE_PERIOD_US=250000u
};
enum source { SRC_NONE, SRC_HISTOGRAM_HORIZON, SRC_INDEPENDENT, SRC_TEST_PATTERN };
enum state { PENDING, ACTIVE, HOOK_ONLY, RESTORED, UNSUPPORTED_HOST, TASK_UNAVAILABLE, HOOK_BUSY, HOOK_MISMATCH };

static const u8 bin_offsets[TDH_BIN_BYTES]={TDH_BIN_OFFSETS};
_Static_assert(sizeof(bin_offsets)==TDH_BIN_BYTES, "32 bin bytes");

/* Counters: relaxed, read only by the export. */
static struct {
    u32 hook_calls,top_frames,other_frames,modified,skip_off,skip_tag,skip_stale,skip_nonzero;
    u32 force_requested,force_skip_capture,force_skip_power,force_unconsumed,force_acknowledged;
    u32 force_marked,force_already_dirty,force_model_missing,frames_after_force,send_pass_calls;
    u32 hh_offers,hh_published,indep_ok,indep_fail,indep_empty,indep_blocked,pattern_frames;
    u32 install_attempts,restores;
    u32 force_skip_no_bins,force_skip_unchanged,force_skip_late_capture,force_skip_queue_busy;
} stat;
static u32 status,hooks_active,force_available,force_pending,expect_forced_frame,send_failed,install_failures;
static u32 last_channel,last_checksum,last_sent_checksum,last_source,last_sent_source;

/* Published bins: a sequence lock (odd while writing). Writers are the GUI
 * task (live sources) and the worker (test pattern), never both for one mode;
 * a try-lock drops a colliding write. The EX-task reader never blocks. */
static u32 bins_seq,bins_lock,bins_time,bins_source;
static u32 bins_words[TDH_BIN_BYTES/4];
static u32 last_hh_time,last_sample_time,have_hh;
static _Alignas(64) u32 samples[256];

static u32 now_us(void)
{
    unsigned long long stamp;
    CALL(US_CLOCK,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

/* Freestanding module builds do not link the compiler's division helper. */
static u32 udiv(u32 n,u32 d)
{
    u32 q=0,r=0;
    for (int bit=31;bit>=0;--bit) {
        r=(r<<1)|((n>>bit)&1u);
        if (r>=d) { r-=d; q|=1u<<bit; }
    }
    return q;
}

static u32 checksum(const u32 words[TDH_BIN_BYTES/4])
{
    u32 h=0x811c9dc5u;
    for (u32 i=0;i<TDH_BIN_BYTES;++i) h=(h^((words[i>>2]>>(8*(i&3)))&0xffu))*0x01000193u;
    return h;
}

static void publish(const u32 words[TDH_BIN_BYTES/4],enum source source)
{
    if (__atomic_exchange_n(&bins_lock,1u,__ATOMIC_ACQUIRE)) return;
    u32 seq=__atomic_load_n(&bins_seq,__ATOMIC_RELAXED);
    __atomic_store_n(&bins_seq,seq+1u,__ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (u32 i=0;i<TDH_BIN_BYTES/4;++i) __atomic_store_n(&bins_words[i],words[i],__ATOMIC_RELAXED);
    __atomic_store_n(&bins_time,now_us(),__ATOMIC_RELAXED);
    __atomic_store_n(&bins_source,source,__ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_store_n(&bins_seq,seq+2u,__ATOMIC_RELEASE);
    STORE(last_checksum,checksum(words));
    STORE(last_source,source);
    __atomic_store_n(&bins_lock,0u,__ATOMIC_RELEASE);
}

/* Returns the source of a consistent, fresh copy, or SRC_NONE. */
static enum source read_bins(u32 words[TDH_BIN_BYTES/4],u32 mode)
{
    for (u32 attempt=0;attempt<3;++attempt) {
        u32 seq=__atomic_load_n(&bins_seq,__ATOMIC_ACQUIRE);
        if (seq&1u) continue;
        for (u32 i=0;i<TDH_BIN_BYTES/4;++i) words[i]=__atomic_load_n(&bins_words[i],__ATOMIC_RELAXED);
        u32 time=__atomic_load_n(&bins_time,__ATOMIC_RELAXED);
        enum source source=(enum source)__atomic_load_n(&bins_source,__ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (__atomic_load_n(&bins_seq,__ATOMIC_RELAXED)!=seq) continue;
        if (!seq || source==SRC_NONE) return SRC_NONE;
        /* Test pattern frames only in test-pattern mode, live bins only in ON. */
        if ((mode==TDH_TEST_PATTERN)!=(source==SRC_TEST_PATTERN)) return SRC_NONE;
        u32 age=now_us()-time;
        if (age>(mode==TDH_TEST_PATTERN ? PATTERN_MAX_AGE_US : LIVE_MAX_AGE_US)) return SRC_NONE;
        return source;
    }
    return SRC_NONE;
}

static u32 pack(const u8 values[TDH_BINS],u32 words[TDH_BIN_BYTES/4])
{
    for (u32 i=0;i<TDH_BIN_BYTES/4;++i) words[i]=0;
    for (u32 j=0;j<TDH_BIN_BYTES;++j)
        words[j>>2]|=(u32)((values[2*j]&15u)<<4|(values[2*j+1]&15u))<<(8*(j&3));
    return 1;
}

/* 256 native bins -> 64 bins of 0..15. Display scale as histogram_horizon:
 * the peak, capped at four times the mean of the non-empty bins. */
static int downsample(const u32 in[256],u32 words[TDH_BIN_BYTES/4])
{
    u32 sums[TDH_BINS],peak=0,total=0,count=0;
    for (u32 i=0;i<TDH_BINS;++i) {
        u32 s=0;
        for (u32 k=0;k<4;++k) {
            u32 v=in[4*i+k];
            s=s+v<s ? 0xffffffffu : s+v;
        }
        sums[i]=s;
        if (s>peak) peak=s;
        if (s) { total=total+s<total ? 0xffffffffu : total+s; ++count; }
    }
    if (!count) return 0;
    u32 mean=udiv(total,count);
    u32 scale=mean>(0xffffffffu>>2) ? peak : mean<<2;
    if (peak<scale) scale=peak;
    u8 values[TDH_BINS];
    for (u32 i=0;i<TDH_BINS;++i) {
        u32 s=sums[i],d=scale;
        if (s>=d) { values[i]=15; continue; }
        while (d>0x0fffffffu) { d>>=1; s>>=1; }
        u32 v=udiv(s*15u+(d>>1),d);
        values[i]=(u8)(v>15 ? 15 : v);
    }
    return (int)pack(values,words);
}

void tdh_offer_samples(const u32 in[256])
{
    COUNT(stat.hh_offers);
    if (tdh_mode()!=TDH_ON) return;
    u32 words[TDH_BIN_BYTES/4];
    if (!downsample(in,words)) return;
    publish(words,SRC_HISTOGRAM_HORIZON);
    STORE(last_hh_time,now_us());
    STORE(have_hh,1u);
    COUNT(stat.hh_published);
}

/* --- Hook A: the top-display snapshot on its way to Nikon's queue -------- */

struct ex_out { u32 buffer,length; u8 route,pad[3]; u32 tag; };

static int is_snapshot(const struct ex_out *out)
{
    return out && out->buffer==SNAPSHOT && out->length==SNAPSHOT_BYTES &&
           out->route==SNAPSHOT_ROUTE && out->tag==SNAPSHOT_TAG;
}

static int targets_zero(const volatile u8 *snapshot)
{
    if (snapshot[1] || snapshot[2] || snapshot[3]) return 0;
    for (u32 i=0;i<TDH_BIN_BYTES;++i) if (snapshot[bin_offsets[i]]) return 0;
    return 1;
}

static __attribute__((noinline)) void fill_snapshot(void)
{
    volatile u8 *snapshot=(volatile u8 *)SNAPSHOT;
    u32 mode=tdh_mode();
    if (mode==TDH_OFF) { COUNT(stat.skip_off); return; }
    if (snapshot[0]!=SNAPSHOT_TAG) { COUNT(stat.skip_tag); return; }
    if (!targets_zero(snapshot)) { COUNT(stat.skip_nonzero); return; }
    u32 words[TDH_BIN_BYTES/4];
    enum source source=read_bins(words,mode);
    if (source==SRC_NONE) { COUNT(stat.skip_stale); return; }
    for (u32 i=0;i<TDH_BIN_BYTES;++i) snapshot[bin_offsets[i]]=(u8)(words[i>>2]>>(8*(i&3)));
    snapshot[3]=TDH_PAGE_HISTOGRAM;
    snapshot[2]=TDH_SIGNATURE_1;
    snapshot[1]=TDH_SIGNATURE_0;
    COUNT(stat.modified);
    STORE(last_sent_checksum,checksum(words));
    STORE(last_sent_source,source);
}

static u32 queue_hook(u32 channel,struct ex_out *out,u32 c,u32 d)
{
    COUNT(stat.hook_calls);
    if (is_snapshot(out)) {
        COUNT(stat.top_frames);
        STORE(last_channel,channel);
        if (__atomic_exchange_n(&expect_forced_frame,0u,__ATOMIC_ACQ_REL)) COUNT(stat.frames_after_force);
        fill_snapshot();
    } else COUNT(stat.other_frames);
    return CALL(EX_QUEUE,u32,u32,struct ex_out *,u32,u32)(channel,out,c,d);
}

/* --- Hook B: Nikon's send pass at the end of the EX manager's batch ----- */

static volatile u32 *top_model_dirty(void)
{
    u32 service=CALL(MODEL_SERVICE,u32,void)();
    if (!service || (service&3u)) return 0;
    u32 table=WORD(service+0xacu),count=WORD(service+0xb0u);
    if (!table || (table&3u) || count<2 || count>64) return 0;
    /* Same bound as Nikon's model loops. */
    for (u32 i=0;i+1<count;++i) {
        u32 model=table+i*MODEL_STRIDE;
        if (WORD(model+0x18u)==TOP_UPDATE_HOOK && WORD(model+0x24u)==TOP_GETTER)
            return (volatile u32 *)(model+4u);
    }
    return 0;
}

static u32 send_pass_hook(u32 a,u32 b,u32 c,u32 d)
{
    COUNT(stat.send_pass_calls);
    if (tdh_mode()!=TDH_OFF && __atomic_exchange_n(&force_pending,0u,__ATOMIC_ACQ_REL)) {
        COUNT(stat.force_acknowledged);
        volatile u32 *dirty=top_model_dirty();
        if (!dirty) COUNT(stat.force_model_missing);
        else if (*dirty) COUNT(stat.force_already_dirty);
        else if (z72_photo_powering_off() || !z72_photo_capture_idle()) COUNT(stat.force_skip_late_capture);
        /* 0x10205632(route) -> [route object+0x1C] 0x1022D83E: 1 while the
         * route's busy list holds a descriptor. Stock calls it on this task
         * right after the queue (0x1020553A). */
        else if (CALL(EX_QUEUE_BUSY,u32,u32)(SNAPSHOT_ROUTE)) COUNT(stat.force_skip_queue_busy);
        else {
            *dirty=1u;
            COUNT(stat.force_marked);
            STORE(expect_forced_frame,1u);
        }
    }
    return CALL(SEND_PASS,u32,u32,u32,u32,u32)(a,b,c,d);
}

struct hook { struct z72_inline_site site; u32 destination; };
/* Islands 0x100FFD68/0x100FFD70 are zero in the stock C 1.70 master and
 * unused by every other feature (extensions/tools/test_top_display_histogram.py). */
static const struct hook queue_site={{0x10205532u,0xf8b1f000u,0x20004605u,0x100ffd68u},(u32)queue_hook};
static const struct hook send_site={{0x106d0c3au,0xfc12f74cu,0xb1286c68u,0x100ffd70u},(u32)send_pass_hook};

static enum z72_inline_result retry(const struct hook *hook,int install)
{
    enum z72_inline_result result=Z72_INLINE_BUSY;
    for (u32 attempt=0;attempt<40 && result==Z72_INLINE_BUSY;++attempt) {
        result=install ? z72_inline_call_install(&hook->site,hook->destination) :
                         z72_inline_call_restore(&hook->site,hook->destination);
        if (result==Z72_INLINE_BUSY) CALL(SLEEP_MS,void,u32)(50);
    }
    return result;
}

static void install(void)
{
    COUNT(stat.install_attempts);
    if (!LOAD(hooks_active)) {
        enum z72_inline_result result=retry(&queue_site,1);
        if (result!=Z72_INLINE_READY) {
            STORE(status,result==Z72_INLINE_MISMATCH ? HOOK_MISMATCH : HOOK_BUSY);
            ++install_failures;
            return;
        }
        STORE(hooks_active,1u);
    }
    /* Without the send-pass hook the bins still ride on Nikon's own sends.
     * A failed send-pass hook is not retried until the next power cycle. */
    if (!LOAD(force_available) && !send_failed) {
        if (retry(&send_site,1)==Z72_INLINE_READY) STORE(force_available,1u);
        else send_failed=1;
    }
    STORE(status,LOAD(force_available) ? ACTIVE : HOOK_ONLY);
}

static void restore(void)
{
    if (LOAD(force_available) && retry(&send_site,0)==Z72_INLINE_READY) STORE(force_available,0u);
    if (LOAD(force_available)) return;
    STORE(force_pending,0u);
    if (retry(&queue_site,0)!=Z72_INLINE_READY) return;
    STORE(hooks_active,0u);
    STORE(status,RESTORED);
    COUNT(stat.restores);
}

/* --- Test pattern and forced sends (module task) ------------------------- */

static __attribute__((noinline)) void test_pattern(u32 phase)
{
    u8 values[TDH_BINS];
    /* A ramp 0..15 across the panel, moving one bin per frame. */
    for (u32 i=0;i<TDH_BINS;++i) values[i]=(u8)(((i+phase)&63u)>>2);
    u32 words[TDH_BIN_BYTES/4];
    pack(values,words);
    publish(words,SRC_TEST_PATTERN);
    COUNT(stat.pattern_frames);
}

static __attribute__((noinline)) void request_send(void)
{
    if (z72_photo_powering_off()) { COUNT(stat.force_skip_power); return; }
    if (!z72_photo_capture_idle()) { COUNT(stat.force_skip_capture); return; }
    /* Force only when there is something new to carry. */
    u32 words[TDH_BIN_BYTES/4];
    if (read_bins(words,tdh_mode())==SRC_NONE) { COUNT(stat.force_skip_no_bins); return; }
    if (checksum(words)==LOAD(last_sent_checksum)) { COUNT(stat.force_skip_unchanged); return; }
    if (__atomic_exchange_n(&force_pending,1u,__ATOMIC_ACQ_REL)) COUNT(stat.force_unconsumed);
    COUNT(stat.force_requested);
    CALL(EVENT_SET,void,u32,u32)(EX_EVENTS,EX_UPDATE_EVENT);
}

static _Alignas(4) unsigned char task_descriptor[28];
static u32 task_control[8];

static void worker(void *argument)
{
    (void)argument;
    u32 phase=0,last_pattern=0,last_force=0;
    for (;;) {
        u32 mode=tdh_mode();
        /* A mismatch is final; a busy installer gets a few more tries. */
        u32 failed=LOAD(status)==HOOK_MISMATCH || install_failures>=10;
        u32 incomplete=!LOAD(hooks_active) || (!LOAD(force_available) && !send_failed);
        if (mode!=TDH_OFF && incomplete && !failed) install();
        else if (mode==TDH_OFF && LOAD(hooks_active)) restore();
        u32 now=now_us();
        if (mode==TDH_TEST_PATTERN && now-last_pattern>=PATTERN_PERIOD_US) {
            last_pattern=now;
            test_pattern(phase++);
        }
        if (mode!=TDH_OFF && LOAD(force_available) && now-last_force>=FORCE_PERIOD_US) {
            last_force=now;
            request_send();
        }
        CALL(SLEEP_MS,void,u32)(mode==TDH_OFF ? 250 : 50);
    }
}

static void start(void)
{
    if (z72_host_detect()!=Z72_HOST_R5) {
        STORE(status,UNSUPPORTED_HOST);
        return;
    }
    const unsigned char *original=z72_native_task_template();
    if (!original || !z72_native_task_start(original,task_descriptor,task_control,worker,1))
        STORE(status,TASK_UNAVAILABLE);
}

/* --- Independent sampler (GUI task, after the native live pass) ---------- */

static int live_view_page(void)
{
    /* The same reads as histogram_horizon's live_view_page(). */
    const u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    const u32 operation=BYTE(DISPLAY_SNAPSHOT);
    return (operation==0 || operation==2 || operation==5) &&
        !BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu &&
        !BYTE(DISPLAY_SNAPSHOT+0x1a6u) && !WORD(0xb181dabcu) &&
        !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
}

static int independent_allowed(void)
{
    /* histogram_horizon's preconditions for the native sampler, without the
     * rear-LCD page, widget and mask checks. Photo live view only. */
    if (WORD(SHOOTING_MODE) || !live_view_page()) return 0;
    if (BYTE(0xb202e294u)) return 0;
    if (CALL(0x104a9825u,u32,void)()) return 0;
    if (!CALL(0x1052336bu,u32,void)()) return 0;
    if (CALL(0x10630d23u,u32,void)()==1) return 0;
    if (CALL(0x1061dd6du,u32,u32)(12)) return 0;
    if (!z72_active_photo_output() || z72_display_work_pending()) return 0;
    u32 (*property)(u32)=CALL(0x1063c7d5u,u32,u32);
    if (property(0x168c)!=1 &&
        !(property(0x112c)==1 && !CALL(0x105b0505u,u32,void)() && !CALL(0x1062031du,u32,void)()))
        return 0;
    _Alignas(4) u8 readiness[0x468];
    CALL(0x106b8dcfu,void,void *)(readiness);
    return !readiness[0x28] && !readiness[0x29];
}

static void after_live(void)
{
    if (tdh_mode()!=TDH_ON) return;
    u32 now=now_us();
    if (LOAD(have_hh) && now-LOAD(last_hh_time)<HH_FRESH_US) return;
    if (now-last_sample_time<SAMPLE_PERIOD_US) return;
    last_sample_time=now;
    if (!independent_allowed()) { COUNT(stat.indep_blocked); return; }
    if (!CALL(NATIVE_SAMPLES,u32,u32 *)(samples)) { COUNT(stat.indep_fail); return; }
    u32 words[TDH_BIN_BYTES/4];
    if (!downsample(samples,words)) { COUNT(stat.indep_empty); return; }
    publish(words,SRC_INDEPENDENT);
    COUNT(stat.indep_ok);
}

/* --- Export log ----------------------------------------------------------- */

static void hex32(char out[9],u32 value)
{
    for (u32 i=0;i<8;++i) out[i]="0123456789abcdef"[(value>>(28-4*i))&15u];
    out[8]=0;
}

static void collect(struct z72_diagnostic_log *log)
{
    static const char *const states[]={"pending","active","hook only (no forced sends)","restored",
        "unsupported host","task unavailable","hook busy","hook mismatch"};
    static const char *const modes[]={"off","on","test pattern"};
    static const char *const sources[]={"none","histogram_horizon","independent","test pattern"};
    char text[2*TDH_BIN_BYTES+1];
    u32 mode=tdh_mode(),words[TDH_BIN_BYTES/4];
    z72_diagnostics_text(log,"mode",modes[mode<TDH_MODE_COUNT ? mode : 0]);
    z72_diagnostics_text(log,"state",states[LOAD(status)]);
    z72_diagnostics_text(log,"hooks",LOAD(hooks_active) ? "installed" : "not installed");
    z72_diagnostics_u32(log,"forced_send_hz",Z72_TDH_RATE_HZ);
    const u32 *counters=(const u32 *)&stat;
    static const char *const names[]={
        "hook_calls","top_frames","other_frames","frames_modified","skip_off","skip_tag",
        "skip_no_fresh_bins","skip_spare_nonzero",
        "force_requested","force_skip_capture","force_skip_power","force_unconsumed","force_acknowledged",
        "force_marked_dirty","force_already_dirty","force_model_missing","frames_after_force","send_pass_calls",
        "hh_offers","hh_published","independent_ok","independent_fail","independent_empty",
        "independent_blocked","pattern_frames","install_attempts","restores",
        "force_skip_no_bins","force_skip_unchanged","force_skip_late_capture","force_skip_queue_busy"};
    _Static_assert(sizeof(names)/sizeof(*names)==sizeof(stat)/sizeof(u32), "one name per counter");
    for (u32 i=0;i<sizeof(names)/sizeof(*names);++i)
        z72_diagnostics_u32(log,names[i],__atomic_load_n(&counters[i],__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"last_channel",LOAD(last_channel));
    u32 source=LOAD(last_source);
    z72_diagnostics_text(log,"last_source",sources[source<4 ? source : 0]);
    source=LOAD(last_sent_source);
    z72_diagnostics_text(log,"last_sent_source",sources[source<4 ? source : 0]);
    hex32(text,LOAD(last_checksum));
    z72_diagnostics_text(log,"last_bins_fnv",text);
    hex32(text,LOAD(last_sent_checksum));
    z72_diagnostics_text(log,"last_sent_fnv",text);
    u32 seq=__atomic_load_n(&bins_seq,__ATOMIC_ACQUIRE);
    for (u32 i=0;i<TDH_BIN_BYTES/4;++i) words[i]=__atomic_load_n(&bins_words[i],__ATOMIC_RELAXED);
    for (u32 i=0;i<TDH_BIN_BYTES;++i) {
        u32 b=(words[i>>2]>>(8*(i&3)))&0xffu;
        text[2*i]="0123456789abcdef"[b>>4];
        text[2*i+1]="0123456789abcdef"[b&15u];
    }
    text[2*TDH_BIN_BYTES]=0;
    z72_diagnostics_text(log,"last_bins",seq ? text : "none");
    z72_diagnostics_u32(log,"last_bins_age_ms",seq ? udiv(now_us()-__atomic_load_n(&bins_time,__ATOMIC_RELAXED),1000u) : 0);
}

static const struct z72_diagnostics_source diagnostics={"top_display_histogram",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_top_display_histogram={
    .setup=&tdh_menu,.load_settings=tdh_load_settings,.install_hooks=start,
    .after_live=after_live,.diagnostics=&diagnostics
};
