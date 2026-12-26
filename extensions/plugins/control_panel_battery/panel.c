/* SPDX-License-Identifier: MIT */
/* Battery percentage on the control panel (top display), beside Nikon's icon.
 *
 * The panel has its own MCU, which draws only the digits and symbols it stores,
 * and a percent sign is not among them. The number, 1 to 99, goes into the two
 * digits of the exposure-compensation slot with the decimal point off, so a
 * full battery reads 99. No MCU firmware is changed. EX below is short for
 * ExMcu, Nikon's name for this MCU.
 *
 * Only the outgoing 112-byte snapshot is edited, with values the MCU accepts in
 * those fields. Nikon packs the snapshot again from its own record for every
 * send, so the next stock frame is Nikon's again. The number stays out while
 * Nikon uses the slot (+/- icon, sign or value) or hides its battery icon.
 * Nikon hides the icon while the ISO, release mode or exposure-compensation
 * button, or a button set to flash mode/compensation, is held, and for about a
 * second after a lens control ring set to ISO or exposure compensation is
 * turned. AC power shows the plug alone.
 *
 * Hooks, installed while the row is ON and restored after OFF:
 *  A  0x10205532  BL 0x10205698, the EX send handing a frame to Nikon's queue.
 *  B  0x106D0C3A  BL 0x1061D462, the send pass at the end of the EX manager's
 *     event batch: marks the panel's model dirty when a resend was requested.
 * Nikon sends this frame when something on the panel changes, and twice a
 * second while its blink timer runs; hook A fills each one. A new percentage
 * alone sends nothing, so a resend is requested when the panel shows another
 * number than it should. */
#include "panel.h"
#include "diagnostics.h"
#include "inline_call.h"
#include "native_task.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
typedef unsigned char u8;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)

enum {
    SNAPSHOT=0xb25db134u, SNAPSHOT_BYTES=0x70u, SNAPSHOT_ROUTE=1u, SNAPSHOT_TAG=4u,
    EX_QUEUE=0x10205699u, EX_QUEUE_BUSY=0x10205633u, SEND_PASS=0x1061d463u, MODEL_SERVICE=0x1052e48du,
    TOP_UPDATE_HOOK=0x1077e90fu, TOP_GETTER=0x1077ea01u, MODEL_STRIDE=0x28u,
    EX_EVENTS=0xb25d8720u, EX_UPDATE_EVENT=0x40u, EVENT_SET=0x1061d3b7u,
    US_CLOCK=0x103a30f1u, SLEEP_MS=0x103dc539u, BATTERY_INFO=0x103f9a2bu, BATTERY_WORDS=20,
    SHOOTING_MODE=0xb25519b8u, CAPTURE_PHASE=0xb23f6a80u, PHASE_STOPPED=4u,
    /* Set to 0 when the EX queue accepts a frame, counted up when it drops one. */
    EX_QUEUE_DROPS=0xb1887becu,
    /* Snapshot offsets. Exposure-compensation slot: icon 0x2c, sign 0x2d/0x2e,
     * number shown or not 0x2f, left digit 0x30, point 0x32, right digit 0x31.
     * Battery: shown or not 0x38, kind 0x39, bars 0x3a. 0x0a is not 0 while the
     * panel shows a fill pattern. */
    S_MODE=0x0a, S_EV_ICON=0x2c, S_EV_SIGN=0x2d, S_EV_ON=0x2f, S_EV_TENS=0x30, S_EV_ONES=0x31, S_EV_POINT=0x32,
    S_BATTERY=0x38, S_BATTERY_KIND=0x39, KIND_PLUG=1, BLANK_DIGIT=255,
    MAX_SHOWN=99, READ_PERIOD_US=2000000u, RESEND_PERIOD_US=500000u, RESEND_TRIES=40, WORKER_MS=250
};
#define UNKNOWN 0xffffffffu
enum state { PENDING, ACTIVE, RESTORED, UNSUPPORTED_HOST, TASK_UNAVAILABLE, HOOK_BUSY, HOOK_MISMATCH };

static u32 status,hooks_active,resend_available,resend_pending,install_failures;
/* The number to show, 1..99, or 0 for none. */
static u32 percent;
/* The number in the panel's last frame, 0 for none. UNKNOWN while a frame is on
 * its way, because the module's task can run in between, and after a dropped
 * one. */
static u32 shown;
/* Nikon's last frame had no room for the number: slot in use, no battery icon,
 * or a fill pattern. Only another frame from Nikon changes that. */
static u32 no_room;
static u32 battery_info[BATTERY_WORDS];

static u32 now_us(void)
{
    unsigned long long stamp;
    CALL(US_CLOCK,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

/* --- The percentage (module task) ----------------------------------------- */

/* The supplying battery's percentage, chosen as the rear display's number
 * chooses it (battery_percent/display.c): +0x05 is 1 with a grip, and +0x07
 * then names the slot in use. The body, slot 1 and slot 2 have 24 bytes each,
 * from +0x08, +0x20 and +0x38: +0 unusable, +2 state (1 for a battery, 2 for
 * external power), +16 percentage. Like Nikon's battery icon (0x106D089E), this
 * ignores a battery that is unusable or not in state 1. The rear display's
 * number checks only the state, and only with a grip. The icon finds its
 * battery by the type byte at +0x04 (1 body, 2 slot 1, 7 slot 2) instead. */
static u32 supplying_percent(void)
{
    const u8 *info=(const u8 *)battery_info;
    u32 part=0x08;
    if (info[0x05]==1) {
        if (info[0x07]!=1 && info[0x07]!=2) return UNKNOWN;
        part=info[0x07]==1 ? 0x20 : 0x38;
    }
    return !info[part] && info[part+2]==1 ? battery_info[(part+16)/4] : UNKNOWN;
}

static __attribute__((noinline)) void read_battery(void)
{
    CALL(BATTERY_INFO,void,u32 *)(battery_info);
    const u32 raw=supplying_percent();
    /* 0 counts as no reading. Nikon's call does not limit the value to 100. */
    const u32 value=raw>100 ? 0 : raw>MAX_SHOWN ? MAX_SHOWN : raw;
    if (value!=LOAD(percent)) STORE(percent,value);
}

/* What the panel should show now, 0 for Nikon's own empty slot. */
static u32 wanted(void) { return panel_enabled() ? LOAD(percent) : 0; }

/* --- Hook A: the top-display snapshot on its way to Nikon's queue -------- */

struct ex_out { u32 buffer,length; u8 route,pad[3]; u32 tag; };

static int is_snapshot(const struct ex_out *out)
{
    return out && out->buffer==SNAPSHOT && out->length==SNAPSHOT_BYTES &&
           out->route==SNAPSHOT_ROUTE && out->tag==SNAPSHOT_TAG;
}

/* Does Nikon's frame leave room for the number? */
static int has_room(const volatile u8 *s)
{
    return s[0]==SNAPSHOT_TAG && !s[S_MODE] && !s[S_EV_ICON] && !s[S_EV_SIGN] &&
           !s[S_EV_ON] && s[S_BATTERY] && s[S_BATTERY_KIND]!=KIND_PLUG;
}

/* Returns the number in the frame, 0 for none. */
static __attribute__((noinline)) u32 edit_snapshot(void)
{
    volatile u8 *s=(volatile u8 *)SNAPSHOT;
    u32 value=wanted();
    const int room=has_room(s);
    STORE(no_room,(u32)!room);
    if (!room || z72_photo_powering_off()) value=0;
    if (value) {
        u32 tens=0,ones=value; /* 1..99 */
        while (ones>=10) { ones-=10; ++tens; }
        s[S_EV_ON]=1;
        s[S_EV_TENS]=tens ? (u8)tens : BLANK_DIGIT;
        s[S_EV_ONES]=(u8)ones;
        s[S_EV_POINT]=0;
    }
    return value;
}

static u32 queue_hook(u32 channel,struct ex_out *out,u32 c,u32 d)
{
    if (!is_snapshot(out)) return CALL(EX_QUEUE,u32,u32,struct ex_out *,u32,u32)(channel,out,c,d);
    STORE(shown,UNKNOWN);
    const u32 value=edit_snapshot();
    const u32 result=CALL(EX_QUEUE,u32,u32,struct ex_out *,u32,u32)(channel,out,c,d);
    /* The queue returns 1 even when it drops the frame. Ask again then. */
    if (!WORD(EX_QUEUE_DROPS)) STORE(shown,value);
    return result;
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

/* A frame is asked for only while photo live view runs with no capture going on.
 * With live view stopped the number waits for Nikon's own frames, and in
 * standby nothing should be sent. Taking the number away after OFF also accepts
 * video and stopped live view, because the row is turned OFF in the menu. */
static int resend_safe(void)
{
    const int off=!panel_enabled();
    if (z72_photo_capture_idle()) return off || !WORD(SHOOTING_MODE);
    return off && BYTE(CAPTURE_PHASE)==PHASE_STOPPED && !BYTE(CAPTURE_PHASE+1u) &&
           !BYTE(0xb1869364u) && !BYTE(0xb1869365u) && !BYTE(0xb186936bu) &&
           !WORD(0xb18693a8u) && !WORD(0xb18693acu);
}

static u32 send_pass_hook(u32 a,u32 b,u32 c,u32 d)
{
    if (__atomic_exchange_n(&resend_pending,0u,__ATOMIC_ACQ_REL)) {
        volatile u32 *dirty=top_model_dirty();
        /* 1 while the route's busy list holds a descriptor: the queue keeps a
         * pointer to the snapshot, so do not repack it yet. */
        if (dirty && !*dirty && !z72_photo_powering_off() && resend_safe() &&
            !CALL(EX_QUEUE_BUSY,u32,u32)(SNAPSHOT_ROUTE)) *dirty=1u;
    }
    return CALL(SEND_PASS,u32,u32,u32,u32,u32)(a,b,c,d);
}

struct hook { struct z72_inline_site site; u32 destination; };
static const struct hook queue_site={{0x10205532u,0xf8b1f000u,0x20004605u,0x100ffce8u},(u32)queue_hook};
static const struct hook send_site={{0x106d0c3au,0xfc12f74cu,0xb1286c68u,0x100ffd70u},(u32)send_pass_hook};

static int installed(const struct hook *hook)
{
    enum z72_inline_result result=Z72_INLINE_BUSY;
    for (u32 attempt=0;attempt<40 && result==Z72_INLINE_BUSY;++attempt) {
        result=z72_inline_call_install(&hook->site,hook->destination);
        if (result==Z72_INLINE_BUSY) CALL(SLEEP_MS,void,u32)(50);
    }
    if (result==Z72_INLINE_READY) return 1;
    STORE(status,result==Z72_INLINE_MISMATCH ? HOOK_MISMATCH : HOOK_BUSY);
    ++install_failures;
    return 0;
}

static void install(void)
{
    /* The resend hook goes in first: a number is never shown without a way to
     * take it off again. */
    if (!LOAD(resend_available)) {
        if (!installed(&send_site)) return;
        STORE(resend_available,1u);
    }
    if (!LOAD(hooks_active)) {
        /* Nikon's frames went by unseen while the hook was out. */
        STORE(no_room,0u);
        STORE(shown,0u);
        if (!installed(&queue_site)) return;
        STORE(hooks_active,1u);
    }
    STORE(status,ACTIVE);
}

/* One try per pass: during a pause here the row could be turned back on and a
 * new number sent just before the frame hook goes out. */
static int restored(const struct hook *hook)
{
    return z72_inline_call_restore(&hook->site,hook->destination)==Z72_INLINE_READY;
}

static void restore(void)
{
    if (LOAD(hooks_active)) {
        if (!restored(&queue_site)) return;
        STORE(hooks_active,0u);
    }
    if (LOAD(resend_available)) {
        STORE(resend_pending,0u);
        if (!restored(&send_site)) return;
        STORE(resend_available,0u);
    }
    STORE(status,RESTORED);
}

/* --- The module task ------------------------------------------------------ */

static __attribute__((noinline)) int request_resend(void)
{
    if (z72_photo_powering_off() || !resend_safe()) return 0;
    STORE(resend_pending,1u);
    CALL(EVENT_SET,void,u32,u32)(EX_EVENTS,EX_UPDATE_EVENT);
    return 1;
}

static __attribute__((noinline)) void service(void)
{
    static u32 last_read,have_read,last_resend,last_want,tries;
    static int last_on;
    const int on=panel_enabled();
    u32 now=now_us();
    if (!on) have_read=install_failures=0; /* Turned back on: read at once, and try busy call sites again. */
    else if (!z72_photo_powering_off() && (!have_read || now-last_read>=READ_PERIOD_US)) {
        last_read=now;
        have_read=1;
        read_battery();
    }
    const int failed=LOAD(status)==HOOK_MISMATCH || install_failures>=10;
    if (on && !failed && !(LOAD(hooks_active) && LOAD(resend_available))) {
        install();
        now=now_us(); /* install() can sleep. */
    }
    const u32 want=wanted(),have=LOAD(shown);
    if (want!=last_want || on!=last_on || want==have) { last_want=want; last_on=on; tries=0; }
    /* Without room in Nikon's last frame there is nothing to add: Nikon sends
     * another frame when that changes. */
    const int differs=LOAD(hooks_active) && want!=have && !(want && !have && LOAD(no_room));
    if (differs && tries<RESEND_TRIES && now-last_resend>=RESEND_PERIOD_US) {
        last_resend=now;
        if (request_resend()) ++tries;
    }
    /* Leave the hooks in until the number is off the panel or 40 requests went
     * unanswered; then Nikon's next frame takes it off. They only pass frames
     * through in OFF, so waiting out a capture is harmless. */
    if (!on && (LOAD(hooks_active) || LOAD(resend_available)) && (!have || tries>=RESEND_TRIES)) restore();
}

static _Alignas(4) unsigned char task_descriptor[28];
static u32 task_control[8];

static void worker(void *argument)
{
    (void)argument;
    for (;;) {
        service();
        CALL(SLEEP_MS,void,u32)(WORKER_MS);
    }
}

static void start(void)
{
    if (!panel_supported()) {
        STORE(status,UNSUPPORTED_HOST);
        return;
    }
    const unsigned char *original=z72_native_task_template();
    if (!original || !z72_native_task_start(original,task_descriptor,task_control,worker,1))
        STORE(status,TASK_UNAVAILABLE);
}

/* --- Export log ----------------------------------------------------------- */

static void collect(struct z72_diagnostic_log *log)
{
    static const char *const states[]={"pending","active","restored",
        "unsupported host","task unavailable","hook busy","hook mismatch"};
    z72_diagnostics_text(log,"mode",panel_enabled() ? "on" : "off");
    z72_diagnostics_text(log,"state",states[LOAD(status)]);
    z72_diagnostics_u32(log,"percent",LOAD(percent));
    z72_diagnostics_u32(log,"shown",LOAD(shown));
    z72_diagnostics_u32(log,"no_room_now",LOAD(no_room));
}

static const struct z72_diagnostics_source diagnostics={"control_panel_battery",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_control_panel_battery={
    .setup=&panel_menu,.load_settings=panel_load_settings,.install_hooks=start,.diagnostics=&diagnostics
};
