/* SPDX-License-Identifier: MIT */
/* Auto capture: watch the camera's recognition frames and fire bursts through
 * the trap focus release engine when the chosen criteria are met. */
#include "auto_capture.h"
#include "subject_af.h"
#include "f2_menu.h"
#include "photo_menu.h"
#include "diagnostics.h"
#include "status_icons.h"
#include "photo_status.h"
#include "../trap_focus/trap.h"
#include "../people_af/people_af_frame.h"

extern __attribute__((visibility("hidden"))) const struct z72_feature z72_auto_capture;
typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(const volatile uint16_t *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),(x),__ATOMIC_RELEASE)
#define INC(v) __atomic_add_fetch(&(v),1u,__ATOMIC_RELAXED)
enum {
    FRAME_OWNER=0xb25ef020u, JOB_COUNT=0x1c4u, JOB_BOXES=0x1c8u, BOX_BYTES=56u,
    SHUTTER_HALF=0xb18698e4u, AF_ON=0xb18698f4u
};

/* armed_session is odd while armed; every arm and disarm moves it on. Only
 * the menu (Disable, or a setting that leaves no criterion) disarms. */
static u32 armed_session,observer_ready;
static u32 frames,subject_frames,motion_frames,global_frames,triggers,refused,arms,disarms,disarm_reason;
static u32 paused_now,resumes,last_pause,pauses[AC_PAUSE_REASONS];
static u32 focus_waits,focus_ok,focus_timeouts,skipped_unfocused,fired_unfocused,focus_dropped;
static u32 focus_frames,focus_afon_frames;

/* Recognition task only. */
static struct ac_motion_state motion;
static struct ac_trigger trigger;
static struct ac_pause pause;
static uint16_t grid[AC_CELLS];
static u32 seen_session,last_eval,subject_tick,subject_seen,motion_tick,motion_seen;

int auto_available(void) { return trap_available() && LOAD(observer_ready); }
int auto_armed(void) { return (LOAD(armed_session)&1u)!=0; }

int auto_arm(void)
{
    if (auto_armed()) return 1;
    if (!auto_available() || !ac_has_criteria(auto_options())) return 0;
    __atomic_add_fetch(&armed_session,1u,__ATOMIC_ACQ_REL);
    INC(arms);
    return 1;
}

void auto_disarm(u32 reason)
{
    u32 session=LOAD(armed_session);
    while (session&1u)
        if (__atomic_compare_exchange_n(&armed_session,&session,session+1u,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
            STORE(disarm_reason,reason);
            INC(disarms);
            trap_cancel_burst();
            trap_hold_half(0);
            z72_photo_menu_refresh_status(&auto_menu);
            return;
        }
}

static void read_boxes(u32 job,struct ac_box *boxes,unsigned *count)
{
    u32 n=WORD(job+JOB_COUNT);
    if (n>AC_MAX_BOXES) n=AC_MAX_BOXES;
    for (u32 i=0;i<n;++i) {
        u32 entry=job+JOB_BOXES+i*BOX_BYTES;
        boxes[i]=(struct ac_box){HALF(entry),HALF(entry+2u),HALF(entry+4u),HALF(entry+6u)};
    }
    *count=n;
}

/* Native shot phase idle (as trap focus reads it). */
static int capture_idle(void) { return BYTE(0xb23f6a80u)==2 && !BYTE(0xb23f6a81u); }

/* Pause, never disarm: menus, playback and review, a held shutter button or
 * AF-ON (the user is shooting), or another capture in progress. Our own burst
 * does not count; the trigger already waits for it. */
static unsigned blocker(void)
{
    if (!z72_f2_photo_context()) return AC_PAUSE_VIEW;
    /* Our own focus half-press, AF-ON and burst are not the user's: calling
     * the native callbacks leaves the physical button words alone. */
    if (trap_burst_busy() || trap_half_ours()) return AC_PAUSE_NONE;
    if (WORD(SHUTTER_HALF) || WORD(AF_ON)) return AC_PAUSE_HOLD;
    return capture_idle() ? AC_PAUSE_NONE : AC_PAUSE_CAPTURE;
}

/* Recognition task, for each 200/203 job, before Nikon's association step. */
static void auto_observe(u32 job)
{
    u32 session=LOAD(armed_session);
    if (!(session&1u)) return;
    u32 kind=WORD(WORD(job+0x0cu)+4u),frame=WORD(job+0x180u),image=WORD(job+0xdcu);
    if (people_af_frame(job,kind,frame,WORD(FRAME_OWNER),image,BYTE(job+0x178u))!=ASSOC_NO_RESULT) return;
    u32 options=auto_options(),tick=z72_subject_af_tick();
    if (session!=seen_session) {
        seen_session=session;
        ac_motion_reset(&motion);
        ac_trigger_reset(&trigger);
        ac_pause_reset(&pause);
        subject_seen=motion_seen=0;
        last_eval=tick-AC_MIN_FRAME_MS;
    }
    INC(frames);
    unsigned why=blocker(),state=ac_pause_step(&pause,why,tick);
    if (state==AC_PAUSE_STARTED) {
        why=pause.reason;
        INC(pauses[why]);
        STORE(last_pause,why);
    }
    STORE(paused_now,state==AC_PAUSED || state==AC_PAUSE_STARTED);
    if (state==AC_PAUSE_STARTED) {
        /* Never hold a half-press or AF-ON into a menu or playback. */
        if (ac_trigger_pause(&trigger)) INC(focus_dropped);
        trap_hold_half(0);
    }
    if (state==AC_PAUSED || state==AC_PAUSE_STARTED) return;
    if (state==AC_RESUMED) {
        /* Back from a menu or a held button: no stale motion or confirmation. */
        ac_motion_reset(&motion);
        ac_trigger_rearm(&trigger);
        subject_seen=motion_seen=0;
        last_eval=tick-AC_MIN_FRAME_MS;
        INC(resumes);
    }
    if (ac_subject_size(options)) {
        struct ac_box boxes[AC_MAX_BOXES];
        unsigned count;
        read_boxes(job,boxes,&count);
        if (ac_subject_hit(boxes,count,ac_subject_size(options),ac_target(options))) {
            subject_tick=tick;
            subject_seen=1;
            INC(subject_frames);
        }
    }
    /* Jobs 200 and 203 can share a frame: measure motion and decide once. */
    if (tick-last_eval<AC_MIN_FRAME_MS) return;
    last_eval=tick;
    if (ac_motion(options)) {
        ac_grid((const uint8_t *)image,AC_WIDTH,grid);
        struct ac_motion_sample sample=ac_motion_measure(&motion,grid,tick,ac_target(options));
        if (sample.global) INC(global_frames);
        if (ac_motion_update(&motion,&sample,tick,ac_motion(options),ac_speed(options))) {
            motion_tick=tick;
            motion_seen=1;
            INC(motion_frames);
        }
    }
    int met=ac_criteria_met(options,tick,subject_tick,subject_seen,motion_tick,motion_seen);
    z72_u32 when;
    struct ac_focus focus={trap_focus_report(&when)==TRAP_FOCUS_READY,when};
    unsigned action=ac_trigger_step(&trigger,met,tick,trap_burst_busy(),ac_wait(options),
                                    &focus,ac_fire_unfocused(options));
    if (trigger.phase==AC_FOCUS) {
        /* AF-ON down reached the camera (a nonzero gate or a user hold skips it). */
        INC(focus_frames);
        if (trap_afon_ours()) INC(focus_afon_frames);
    }
    if (LOAD(armed_session)!=session) action=action==AC_ACT_NONE ? AC_ACT_NONE : AC_ACT_RELEASE;
    switch (action) {
    case AC_ACT_FOCUS:
        INC(focus_waits);
        trap_hold_half(1);
        break;
    case AC_ACT_SKIP:
        INC(focus_timeouts);
        INC(skipped_unfocused);
        trap_hold_half(0);
        break;
    case AC_ACT_RELEASE:
        trap_hold_half(0);
        break;
    case AC_ACT_FIRE_UNFOCUSED:
        INC(focus_timeouts);
        INC(fired_unfocused);
        /* fall through */
    case AC_ACT_FIRE:
        if (action==AC_ACT_FIRE) INC(focus_ok);
        if (trap_request_burst(ac_shots(options))) INC(triggers);
        else INC(refused);
        break;
    default:
        break;
    }
}

/* Own the shutter only while focusing, shooting or holding focus, so armed
 * and watching does not block screenshots; pre-capture and pixel shift are
 * user-started and already pause auto capture. */
static int auto_owns_capture(void)
{
    return auto_armed() && (trap_burst_busy() || trap_half_ours() ||
                            trigger.phase==AC_FOCUS || trigger.phase==AC_BUSY);
}

static void auto_install(void)
{
    if (z72_subject_af_observe(auto_observe)) STORE(observer_ready,1);
    z72_photo_menu_refresh_status(&auto_menu);
}

static z72_u32 status_icon_id;
static void bind_status_icon(z72_u32 first_label,z72_u32 first_icon)
{
    (void)first_label;
    status_icon_id=first_icon;
}
static z72_u32 status_icon(void) { return auto_armed() ? status_icon_id : 0; }

static const struct z72_icon_resource status_images[]={
    {0,sizeof(status_auto),{0,0},status_auto},
};
static const struct z72_menu_resources status_resources={
    .icons=sizeof(status_images)/sizeof(*status_images),.images=status_images,.bind=bind_status_icon
};

static void collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"available",auto_available());
    z72_diagnostics_u32(log,"armed",auto_armed());
    z72_diagnostics_u32(log,"owns_capture",auto_owns_capture());
    z72_photo_status_report(log);
    z72_diagnostics_u32(log,"settings",auto_options());
    z72_diagnostics_u32(log,"frames",LOAD(frames));
    z72_diagnostics_u32(log,"subject_frames",LOAD(subject_frames));
    z72_diagnostics_u32(log,"motion_frames",LOAD(motion_frames));
    z72_diagnostics_u32(log,"camera_moved_frames",LOAD(global_frames));
    z72_diagnostics_u32(log,"triggers",LOAD(triggers));
    z72_diagnostics_u32(log,"refused",LOAD(refused));
    z72_diagnostics_u32(log,"paused",LOAD(paused_now));
    z72_diagnostics_u32(log,"last_pause",LOAD(last_pause));
    z72_diagnostics_u32(log,"pauses_view",LOAD(pauses[AC_PAUSE_VIEW]));
    z72_diagnostics_u32(log,"pauses_hold",LOAD(pauses[AC_PAUSE_HOLD]));
    z72_diagnostics_u32(log,"pauses_capture",LOAD(pauses[AC_PAUSE_CAPTURE]));
    z72_diagnostics_u32(log,"pauses_gap",LOAD(pauses[AC_PAUSE_GAP]));
    z72_diagnostics_u32(log,"resumes",LOAD(resumes));
    z72_diagnostics_u32(log,"focus_waits",LOAD(focus_waits));
    z72_diagnostics_u32(log,"focus_ok",LOAD(focus_ok));
    z72_diagnostics_u32(log,"focus_timeouts",LOAD(focus_timeouts));
    z72_diagnostics_u32(log,"skipped_unfocused",LOAD(skipped_unfocused));
    z72_diagnostics_u32(log,"fired_unfocused",LOAD(fired_unfocused));
    z72_diagnostics_u32(log,"focus_dropped",LOAD(focus_dropped));
    z72_diagnostics_u32(log,"focus_frames",LOAD(focus_frames));
    z72_diagnostics_u32(log,"focus_afon_frames",LOAD(focus_afon_frames));
    z72_diagnostics_u32(log,"arms",LOAD(arms));
    z72_diagnostics_u32(log,"disarms",LOAD(disarms));
    z72_diagnostics_u32(log,"disarm_reason",LOAD(disarm_reason));
}
static const struct z72_diagnostics_source diagnostics={"auto_capture",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_auto_capture={
    .setup=&auto_menu,.load_settings=auto_load,.install_hooks=auto_install,
    .owns_photo_capture=auto_owns_capture,
    .resources=&status_resources,.photo_status_icon=status_icon,.diagnostics=&diagnostics
};
