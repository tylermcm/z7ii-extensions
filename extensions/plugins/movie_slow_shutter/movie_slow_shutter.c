/* SPDX-License-Identifier: MIT */
#include "movie_raw_source.h"
#include "slow_shutter.h"
#include "movie_capture.h"
#include "movie_timing.h"
#include "inline_call.h"
#include "code_copy.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(const volatile unsigned short *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

static int powering_off(void)
{
    /* SysC BootShutDown owns these request and phase bytes. */
    return BYTE(0xb2098509u) || BYTE(0xb2098521u) || BYTE(0xb20984e8u);
}

enum {
    MOVIE_TV=0x020cu, MOVIE_MODE=0x168cu, RECORDED_MS=0xb1f58f44u,
    MOVIE_SIZE=0x0c01u, MOVIE_RATE=0x0c02u, MOVIE_SLOW_MOTION=0x0c03u, MOVIE_AREA=0x0c3du,
    SHOOTING_MODE=0xb25519b8u, SENSOR=0xb18a769cu, SENSOR_PERIOD=0xb2b36684u,
    FPS_NUM=0xb1f5995cu, FPS_DEN=0xb1f59960u,
    SENSOR_STATE=0xb1868510u, SENSOR_EVENTS=0xb23ed628u, TIMING_EVENT=0x10u,
    SENSOR_REQUEST=0xb23ed6e8u, NATIVE_TIMING=0x102d9acfu,
    ENCODER_SLOT=0xb1f58dfcu, ENCODER_NATIVE=0x10485e77u, ENCODER_ARGS=0xb1f58e50u,
    DIAL_ACTIVE=0xb1811ef8u,
    CODEC_RETIRED=0xb1808da8u, RECORDER_STOP=RAW_ENCODER_PHASE+1u,
    TV_30=120u, TV_25=112u, TV_20=104u, TV_15=96u, TV_13=88u, TV_10=80u, TV_8=72u,
    TV_6=64u, TV_5=56u, TV_4=48u, TV_3=40u, TV_2_5=32u, TV_2=24u,
    TV_1_6=16u, TV_1_3=8u, TV_1=0u, TV_UNIT=192u, NO_SLOW_TV=0xffffffffu,
    RANGE_CAPACITY=109u, EXTRA_SPEEDS=14u, UHD_EXTRA_SPEEDS=7u
};
enum { IDLE, APPLY, RESTORE };
enum { CAPTURE_FAILED, CAPTURE_FINISHED, CAPTURE_RESTORE_FAILED };
enum { VIDEO_OK, VIDEO_STOPPED, VIDEO_FAILED };
enum { CAPTURE_IDLE, CAPTURE_REQUESTED, CAPTURE_RUNNING, CAPTURE_DRAINING };
struct shutter_range {
    u32 property, flags, count;
    u32 *values;
};

struct movie_format {
    u32 size, encoder_size, raw_type, raw_width, raw_height, raw_stride;
    u32 width, height, stride, rows, crop_x, uv_offset, slot_bytes;
    u32 extra_speeds, min_buffers, max_buffers, copy_ms;
};
static const struct movie_format hd={
    1u,1u,RAW_TYPE,RAW_WIDTH,RAW_HEIGHT,RAW_STRIDE,
    1920u,1080u,1920u,1088u,0u,0x1ffe00u,0x339800u,
    /* A source shares one private copy across its repeated frames. Two
     * previous copies can remain active while the next source arrives. */
    EXTRA_SPEEDS,3u,9u,35u
};
static const struct movie_format uhd={
    2u,0u,0x10u,3826u,2158u,5744u,
    3840u,2160u,3984u,2176u,128u,0x848700u,0xc6cc00u,
    UHD_EXTRA_SPEEDS,1u,1u,160u
};

struct movie_rate {
    const struct movie_format *format;
    u32 setting, encoder, numerator, denominator, period_us, stock_tv;
};
static const struct movie_rate movie_rates[]={
    {&hd,5u,3u,25000u,1000u,40000u,891u}, {&hd,6u,4u,24000u,1001u,41708u,880u},
    {&uhd,5u,3u,25000u,1000u,40000u,891u}, {&uhd,6u,4u,24000u,1001u,41708u,880u},
    {&uhd,4u,2u,30000u,1001u,33367u,942u}
};
static const u32 extra_speeds[EXTRA_SPEEDS]={
    TV_1,TV_1_3,TV_1_6,TV_2,TV_2_5,TV_3,TV_4,TV_5,TV_6,TV_8,TV_10,TV_13,TV_15,TV_20
};
static const struct movie_rate *clip_rate,*range_rate,*preview_rate;
static u32 clip_tv;
static u32 preview_stock_unit,preview_stock_tv;

static int vfr_active(void);

static int live_shutter(const struct movie_rate *rate)
{
    return rate->format==&hd || vfr_active();
}

static u32 task_control[8], task_descriptor[7], enabled, capture, capture_fault;
static u32 stock_values[RANGE_CAPACITY], stock_flags, stock_count, added_speeds;
static int worker_running, timing_installed;
static struct {
    u32 phase, unit, tv;
    u32 slow_status, restored, slow_started;
} timing;
static u32 codec_state, codec_input_mode;

static void encoder_task(u32 events);
#include "movie_slow_shutter_diagnostics.h"

static u32 tick(void) { return CALL(0x1062e59du,u32,void)(); }
static void sleep_ms(u32 ms) { CALL(0x103dc539u,void,u32)(ms); }
static u32 property(u32 id) { return CALL(0x10634177u,u32,u32)(id); }

static int manual_movie(void)
{
    return !z72_movie_capture_owned() && WORD(SHOOTING_MODE)==1u && property(MOVIE_MODE)==1u &&
           CALL(0x10779877u,u32,void)()==1u && !CALL(0x1063c7d5u,u32,u32)(MOVIE_SLOW_MOTION);
}

static const struct movie_rate *supported_settings(void)
{
    u32 (*setting)(u32)=(void *)0x1063c7d5u;
    if (!manual_movie() || setting(MOVIE_AREA)!=4u) return 0;
    const u32 size=setting(MOVIE_SIZE), rate=setting(MOVIE_RATE);
    for (u32 i=0;i<sizeof(movie_rates)/sizeof(movie_rates[0]);++i)
        if (movie_rates[i].format->size==size && movie_rates[i].setting==rate) return &movie_rates[i];
    return 0;
}

static int recording(void)
{
    const u32 encoder=BYTE(RAW_ENCODER_PHASE);
    return BYTE(RAW_MOVIE_PHASE)==1u && (encoder==1u || encoder==2u);
}

static int recorder_stopping(void)
{
    /* MOVS_RF latches this byte when it takes the native stop request. */
    return BYTE(RECORDER_STOP) || BYTE(RAW_MOVIE_PHASE)>1u || BYTE(RAW_ENCODER_PHASE)==3u;
}

static int stopping(void)
{
    return recorder_stopping() || WORD(PENDING_STOP);
}

static int sensor_format_matches(const struct movie_rate *rate)
{
    const u32 mode=BYTE(SENSOR);
    return rate->format==&hd ? mode==9u : mode==6u || mode==7u;
}

static int sensor_mode_matches(const struct movie_rate *rate)
{
    return sensor_format_matches(rate) &&
           BYTE(SENSOR+0x5au)==rate->setting && BYTE(SENSOR+0x5bu)==0u;
}

static int recording_source_matches(void)
{
    const u32 num=WORD(FPS_NUM), den=WORD(FPS_DEN);
    const struct movie_format *format=clip_rate->format;
    /* UHD submits the validated YUV descriptor at 10269F5E. The native
     * input task can refill either RAW bank (102384D4) between clips.
     * Only the HD early ISP path addresses RAW slots by index. */
    return (clip_rate->setting==5u ? den && den<=0xffffffffu/25u && num==25u*den :
            num==clip_rate->numerator && den==clip_rate->denominator) &&
           z72_raw_layout_matches(format->raw_type,2u,format->raw_width,format->raw_height,format->raw_stride) &&
           (format==&uhd || z72_raw_slots_match());
}

static int target_sensor(void)
{
    return sensor_mode_matches(clip_rate) && recording_source_matches();
}

static int target_recording(void)
{
    return recording() && target_sensor() && manual_movie();
}

static void trace_startup_timeout(void)
{
    const struct movie_format *format=clip_rate->format;
    TRACE(startup_recording,recording());
    TRACE(startup_manual,manual_movie());
    TRACE(startup_type,BYTE(CAPTURE_TYPE));
    TRACE(startup_pending,WORD(PENDING_STOP));
    TRACE(startup_layout,z72_raw_layout_matches(format->raw_type,2u,format->raw_width,
                                                format->raw_height,format->raw_stride));
    TRACE(startup_slots_match,z72_raw_slots_match());
    TRACE(startup_num,WORD(FPS_NUM));
    TRACE(startup_den,WORD(FPS_DEN));
    TRACE(startup_mode,BYTE(SENSOR));
    TRACE(startup_rate,BYTE(SENSOR+0x5au));
    TRACE(startup_policy,BYTE(SENSOR+0x5bu));
    TRACE(request_rate,BYTE(SENSOR_REQUEST+0x24u));
    TRACE(request_policy,BYTE(SENSOR_REQUEST+0x38u));
    TRACE(startup_timeout,1u);
}

static u32 slow_selection(void)
{
    u32 tv;
    if (!CALL(0x101017d9u,int,u32,u32 *)(MOVIE_TV,&tv)) return NO_SLOW_TV;
    return tv<=TV_20 && !(tv&7u) ? tv : NO_SLOW_TV;
}

static u32 supported_shutter(const struct movie_rate *rate)
{
    const u32 tv=slow_selection();
    return tv<=extra_speeds[rate->format->extra_speeds-1u] ? tv : NO_SLOW_TV;
}

static int vfr_arm(u32 audio_mode);
static void vfr_encoder_task(u32 events);
static u32 post_timing(const struct movie_rate *rate);
static int restore_preview(const struct movie_rate *rate);
static u32 measured_period(void);
static u32 vfr_setup_failed;

static void encoder_task(u32 events)
{
    if ((events&1u) && !BYTE(RAW_ENCODER_PHASE)) {
        __atomic_add_fetch(&trace.clip_number,1u,__ATOMIC_RELAXED);
        TRACE(startup_posts,0u);
        TRACE(startup_slots_match,0xffffffffu);
        TRACE(startup_timeout,0u);
        TRACE(preview_start,0u);
        TRACE(first_input_ms,0u);
        TRACE(first_period_us,0u);
        TRACE(first_bundle,0u);
        TRACE(start_repeats,0u);
        TRACE(start_spread_ms,0u);
        TRACE(checkpoint,REC_START);
        TRACE(start_events,events);
        TRACE(arguments,WORD(ENCODER_ARGS+0x64u));
        TRACE(tv,slow_selection());
        TRACE(post_status,0xffffffffu);
        TRACE(timing_status,0xffffffffu);
        TRACE(period_us,0u);
        TRACE(graph_frames,0u);
        TRACE(buffers_allocated,0u);
        TRACE(carried,0u);
        TRACE(apply_recorded_ms,0xffffffffu);
        TRACE(result,0xffffffffu);
        TRACE(mux_status,MUX_NOT_REACHED);
        TRACE(mux_submitted,0u);
        TRACE(mux_samples,0u);
        TRACE(mux_first_frame,0u);
        TRACE(mux_sample_flags,0u);
        TRACE(mux_writer_events,0u);
        TRACE(mux_audio_samples,0u);
        TRACE(mux_elapsed_ms,0u);
        TRACE(mux_video_ticks,0u);
        TRACE(mux_frame,0u);
        TRACE(mux_interval_ms,0u);
        TRACE(native_limit_ms,0u);
        TRACE(storage_budget_mib,0u);
        TRACE(storage_used_mib,0u);
        TRACE(stop_condition,0u);
        TRACE(live_failure,0u);
        TRACE(live_failure_ms,0u);
        TRACE(timing_retries,0u);
        TRACE(last_retry_ms,0u);
        TRACE(last_retry_result,0u);
        TRACE(last_selection_ms,0u);
        TRACE(last_selection,0u);
    }
    /* The native task dispatches event bits, including a coalesced start. */
    if ((events&1u) && !powering_off() && !BYTE(RAW_ENCODER_PHASE) && !WORD(PENDING_STOP) &&
        __atomic_load_n(&enabled,__ATOMIC_ACQUIRE) &&
        __atomic_load_n(&capture,__ATOMIC_ACQUIRE)==CAPTURE_IDLE &&
        !BYTE(ENCODER_ARGS+0x64u) && BYTE(ENCODER_ARGS+0x65u)==1u &&
        !BYTE(ENCODER_ARGS+0x58u) && !WORD(ENCODER_ARGS+0x70u)) {
        const struct movie_rate *rate=supported_settings();
        const u32 audio_mode=BYTE(ENCODER_ARGS+0x69u);
        if (rate && audio_mode<=2u &&
            BYTE(ENCODER_ARGS+0x66u)==rate->format->encoder_size && BYTE(ENCODER_ARGS+0x67u)==rate->encoder &&
            __atomic_load_n(&range_rate,__ATOMIC_ACQUIRE)==rate) {
            /* 104862AA filled the private copy that 10485CB4 consumes next. */
            clip_rate=rate;
            clip_tv=supported_shutter(rate);
            TRACE(checkpoint,REC_ARMED);
            vfr_setup_failed=rate->format==&uhd && !vfr_arm(audio_mode);
            if (!vfr_setup_failed)
                *(volatile unsigned char *)(ENCODER_ARGS+0x65u)=0;
            __atomic_store_n(&capture,CAPTURE_REQUESTED,__ATOMIC_RELEASE);
        }
    }
    if (vfr_active()) {
        vfr_encoder_task(events);
        return;
    }
    CALL(ENCODER_NATIVE,void,u32)(events);
}

static int install_encoder(void)
{
    if (WORD(ENCODER_SLOT)==(u32)encoder_task) return 1;
    return z72_movie_hook_replace(ENCODER_SLOT,ENCODER_NATIVE,(u32)encoder_task);
}

static void uninstall_encoder(void)
{
    z72_movie_hook_replace(ENCODER_SLOT,(u32)encoder_task,ENCODER_NATIVE);
}

static int read_range(struct shutter_range *range,u32 *values)
{
    *range=(struct shutter_range){0,0,0,values};
    return CALL(0x101011f5u,int,u32,struct shutter_range *,u32)(MOVIE_TV,range,RANGE_CAPACITY*4u) &&
        range->property==MOVIE_TV && range->values==values && range->count && range->count<=RANGE_CAPACITY;
}

static u32 write_range(const struct shutter_range *range)
{
    return CALL(0x1010142fu,u32,const struct shutter_range *)(range);
}

static int owns_range(const struct shutter_range *range)
{
    if (!stock_count || !added_speeds || range->flags!=stock_flags || range->count!=stock_count+added_speeds) return 0;
    for (u32 i=0;i<added_speeds;++i)
        if (range->values[i]!=extra_speeds[i]) return 0;
    for (u32 i=0;i<stock_count;++i)
        if (range->values[i+added_speeds]!=stock_values[i]) return 0;
    return 1;
}

static int install_timing(void);
static int install_shutter_hud(void);

static void sync_range(void)
{
    if (BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE)) return;
    const int on=__atomic_load_n(&enabled,__ATOMIC_ACQUIRE);
    if (!on && !stock_count) {
        if (WORD(ENCODER_SLOT)==(u32)encoder_task) uninstall_encoder();
        return;
    }
    const struct movie_rate *rate=on && !__atomic_load_n(&capture_fault,__ATOMIC_ACQUIRE) ?
        supported_settings() : 0;
    const int uhd30=rate && rate->setting==4u;
    const u32 extra=rate ? rate->format->extra_speeds : 0u;
    u32 values[RANGE_CAPACITY];
    struct shutter_range live;
    if (!read_range(&live,values)) return;
    const int own=owns_range(&live);
    const int eligible=own || (!live.flags && (values[0]==TV_25 || (uhd30 && values[0]==TV_30)) &&
                               live.count<=RANGE_CAPACITY-extra);
    /* The native range listener discards notifications while the dial task is inactive. */
    if (rate && eligible && (!own || added_speeds!=extra) && !WORD(DIAL_ACTIVE)) return;
    if (!rate || !eligible || (own && added_speeds!=extra) || !install_shutter_hud() ||
        !install_timing() || !install_encoder()) {
        if (own && manual_movie() && slow_selection()!=NO_SLOW_TV) {
            const u32 stock_tv=stock_values[0];
            CALL(0x106342dfu,u32,u32,u32)(MOVIE_TV,stock_tv>=TV_25 ? stock_tv : TV_25);
            if (slow_selection()!=NO_SLOW_TV) return;
        }
        const struct movie_rate *preview=__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE);
        if (preview && !restore_preview(preview)) return;
        const struct shutter_range stock={MOVIE_TV,stock_flags,stock_count,stock_values};
        if (own && !write_range(&stock)) return;
        __atomic_store_n(&range_rate,0,__ATOMIC_RELEASE);
        stock_count=added_speeds=0;
        uninstall_encoder();
    } else if (own) {
        __atomic_store_n(&range_rate,rate,__ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&range_rate,0,__ATOMIC_RELEASE);
        for (u32 i=0;i<live.count;++i) {
            if (values[i]<TV_25) return;
            stock_values[i]=values[i];
        }
        stock_flags=live.flags;
        stock_count=live.count;
        for (u32 i=live.count;i>0;--i) values[i+extra-1u]=values[i-1u];
        for (u32 i=0;i<extra;++i) values[i]=extra_speeds[i];
        live.count+=extra;
        if (write_range(&live)) {
            added_speeds=extra;
            __atomic_store_n(&range_rate,rate,__ATOMIC_RELEASE);
        }
    }
}

static int stock_period(const struct movie_rate *rate,u32 period)
{
    return period>=rate->period_us-50u && period<=rate->period_us+50u;
}

static int slow_period(u32 tv,u32 period)
{
    if (tv>=TV_15) return period>=66500u && period<=67000u;
    if (tv>=TV_8) return period>=133200u && period<=134000u;
    if (tv>=TV_4) return period>=266500u && period<=267500u;
    if (tv==TV_3) return period>=316700u && period<=317400u;
    if (tv==TV_2_5) return period>=400100u && period<=400800u;
    if (tv==TV_2) return period>=500200u && period<=501000u;
    if (tv==TV_1_6) return period>=633500u && period<=634500u;
    if (tv==TV_1_3) return period>=800300u && period<=801300u;
    return period>=1000500u && period<=1001500u;
}

static u32 frame_period(u32 count,u32 line)
{
    /* The native frame count is a word. These bounds keep the product in 32 bits. */
    return count<0x40000u && line<0x4000u ? count*line/72u : 0u;
}

static u32 measured_period(void)
{
    return frame_period(WORD(SENSOR+0x94u),HALF(SENSOR+0x9cu));
}

static int sensor_shutter_matches(const struct movie_rate *rate,u32 tv)
{
    const u32 period=measured_period();
    return tv==NO_SLOW_TV ? stock_period(rate,period) :
        HALF(SENSOR+0x0cu)==TV_UNIT && WORD(SENSOR+0x10u)==tv*8u && slow_period(tv,period);
}

#include "movie_slow_shutter_isp_early.h"
#include "movie_slow_shutter_frames.h"
#include "movie_slow_shutter_vfr.h"
#include "movie_slow_shutter_hud.h"

static int timing_callback_ready(void)
{
    const u32 state=BYTE(SENSOR_STATE+5u);
    return !powering_off() && state!=1u && state!=2u && !WORD(SENSOR_STATE+0x90u) &&
           (int)WORD(SENSOR_EVENTS+0x20u)>0;
}

static int timing_task_ready(void)
{
    return !WORD(PENDING_STOP) && timing_callback_ready();
}

static int native_recording_request_ready(const struct movie_rate *rate)
{
    return timing_callback_ready() && sensor_format_matches(rate) && BYTE(SENSOR_REQUEST+0x24u)==rate->setting &&
           BYTE(SENSOR_REQUEST+0x38u)==0u;
}

static int recording_request_ready(const struct movie_rate *rate)
{
    return !WORD(PENDING_STOP) && native_recording_request_ready(rate);
}

static int valid_event_target(const struct movie_rate *rate)
{
    return recording_request_ready(rate) && sensor_mode_matches(rate);
}

static int preview_window(void)
{
    const u32 movie=BYTE(RAW_MOVIE_PHASE);
    const u32 state=__atomic_load_n(&capture,__ATOMIC_ACQUIRE), encoder=BYTE(RAW_ENCODER_PHASE);
    if (powering_off()) return 0;
    if (state==CAPTURE_DRAINING) return movie!=1u || stopping();
    if (state==CAPTURE_RUNNING && stopping()) return 1;
    return movie<=1u && (state==CAPTURE_IDLE ? !encoder : encoder<=2u);
}

static int preview_type(const struct movie_rate *rate)
{
    return BYTE(CAPTURE_TYPE)==(rate->format==&hd ? 0x1du : 0x1fu);
}

static int preview_available(const struct movie_rate *rate)
{
    return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE) && !__atomic_load_n(&capture_fault,__ATOMIC_ACQUIRE) &&
           preview_window() && preview_type(rate) && manual_movie();
}

static int valid_preview_timing(const struct movie_rate *rate,u32 setting,u32 policy,int handoff)
{
    /* The native mode-6/7/9 tables accept slow Tv with policies 0 and 5.
     * The first native request after REC can itself set the preview cadence. */
    return sensor_format_matches(rate) && setting>=(rate->format==&hd ? 2u : 4u) && setting<=6u &&
           (policy==0u || policy==5u) && (handoff ||
           (BYTE(SENSOR+0x5au)==setting && BYTE(SENSOR+0x5bu)==policy));
}

static int carry_preview_shutter(const struct movie_rate *rate,u32 tv)
{
    if (tv==NO_SLOW_TV) return 0;
    if (rate->format==&hd)
        return tv>=TV_4 && __atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE)==rate;
    /* The first native REC timing request can precede MOVS_RF startup. */
    if (vfr_active()) return vfr.preview_start && clip_rate==rate &&
        __atomic_load_n(&output.enabled,__ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&vfr.stop_ms,__ATOMIC_ACQUIRE);
    return __atomic_load_n(&capture,__ATOMIC_ACQUIRE)==CAPTURE_IDLE &&
           !BYTE(RAW_ENCODER_PHASE) && WORD(ENCODER_SLOT)==(u32)encoder_task &&
           __atomic_load_n(&enabled,__ATOMIC_ACQUIRE) && supported_settings()==rate;
}

static int same_tv(u32 unit,u32 tv)
{
    return unit && unit<0x8000u && (int)tv>0 &&
           CALL(0x1026dc3bu,int,u32,u32,u32,u32)(unit,tv,timing.unit,timing.tv);
}

static int slow_tv(u32 unit,u32 tv,u32 setting)
{
    return unit && unit<0x8000u && (int)tv>=0 &&
        CALL(0x1026dc3bu,int,u32,u32,u32,u32)(unit,tv,TV_UNIT,setting*8u);
}

static u32 live_timing(const volatile u32 *request)
{
    if (powering_off()) return CALL(NATIVE_TIMING,u32,const volatile u32 *)(request);
    const u32 phase=__atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE);
    const struct movie_rate *range=__atomic_load_n(&range_rate,__ATOMIC_ACQUIRE);
    if (!phase && (!range || !manual_movie())) return CALL(NATIVE_TIMING,u32,const volatile u32 *)(request);
    const struct movie_rate *previous=__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE);
    const int draining=__atomic_load_n(&capture,__ATOMIC_ACQUIRE)==CAPTURE_DRAINING ||
        (phase==APPLY && stopping());
    const struct movie_rate *rate=phase ? clip_rate : previous && preview_window() ? previous : range;
    u32 copy[0x3cu/4u];
    int applying=0;
    const int owns_preview=rate && previous==rate;
    const int start_path=!phase && !draining && rate==range && (owns_preview || rate->format==&uhd) &&
        (u32)request==SENSOR_REQUEST && BYTE(CAPTURE_TYPE)==rate->format->raw_type &&
        !recorder_stopping() && native_recording_request_ready(rate) && manual_movie();
    const int tail_path=phase==APPLY && draining && BYTE(RAW_MOVIE_PHASE) && (u32)request==SENSOR_REQUEST &&
        BYTE(CAPTURE_TYPE)==rate->format->raw_type && native_recording_request_ready(rate);
    const int preview_path=rate && (!phase || (draining && phase==APPLY)) &&
        (u32)request==SENSOR_REQUEST && preview_window() && preview_type(rate) &&
        (owns_preview || preview_available(rate)) && (draining ? timing_callback_ready() : timing_task_ready()) &&
        valid_preview_timing(rate,BYTE(SENSOR_REQUEST+0x24u),BYTE(SENSOR_REQUEST+0x38u),draining);
    const int eligible=start_path || tail_path || preview_path || (rate && (u32)request==SENSOR_REQUEST &&
        (WORD(SHOOTING_MODE)==1u || owns_preview) && valid_event_target(rate));
    const u32 selected=eligible ? supported_shutter(rate) : NO_SLOW_TV;
    int carried=start_path && carry_preview_shutter(rate,selected);
    const int follow=phase && live_shutter(clip_rate);
    const u32 active_unit=HALF(SENSOR+0x0cu), active_tv=WORD(SENSOR+0x10u);
    const int preview=preview_path && rate==range && selected!=NO_SLOW_TV && preview_available(rate) &&
        (owns_preview || (active_unit && active_unit<0x8000u && (int)active_tv>=0));
    const int was_preview=eligible && owns_preview && (!phase || preview_path);
    if (eligible && (selected!=NO_SLOW_TV || follow || was_preview)) {
        /* While the RAW queue is stopping, preserve only the Tv already applied. */
        const int hold_tail=tail_path && selected!=NO_SLOW_TV && sensor_mode_matches(rate) &&
            sensor_shutter_matches(rate,selected);
        applying=phase==APPLY && !preview_path && selected!=NO_SLOW_TV && (follow || selected==clip_tv) &&
                 (hold_tail || ((recording() || (draining && BYTE(RAW_MOVIE_PHASE))) && target_sensor())) &&
                 !__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE);
        if (draining && !preview_path && !applying)
            return CALL(NATIVE_TIMING,u32,const volatile u32 *)(request);
        /* The native dispatcher owns the pending request. Change Tv in a private
         * copy, leaving the producer's request and comparison cache intact. */
        for (u32 i=0;i<sizeof(copy)/sizeof(copy[0]);++i) copy[i]=request[i];
        int stable=1;
        for (u32 i=0;i<sizeof(copy)/sizeof(copy[0]);++i) stable&=copy[i]==request[i];
        const u32 unit=copy[2]&0xffffu, tv=copy[3];
        /* The producer can still hold the previous Tv when the worker posts a change. */
        const int valid_tv=unit && unit<0x8000u && (int)tv>=0;
        const int pending_slow=valid_tv && tv<=0x20000u && tv*TV_UNIT<=unit*(TV_20*8u);
        const u32 setting=copy[0x24u/4u]&255u, policy=copy[0x38u/4u]&255u;
        if (stable && (preview_path ? valid_preview_timing(rate,setting,policy,draining) :
                       setting==rate->setting && !policy) &&
            ((follow || preview || was_preview || carried) ? valid_tv && (selected!=NO_SLOW_TV || pending_slow) :
             slow_tv(unit,tv,selected) || (phase && slow_tv(unit,tv,clip_tv)) ||
             (applying && same_tv(unit,tv))) &&
            __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)==phase && supported_shutter(rate)==selected &&
            !powering_off() && (!preview_path || (preview_window() && preview_type(rate))) &&
            (!tail_path || BYTE(CAPTURE_TYPE)==rate->format->raw_type) &&
            (!carried || (!recorder_stopping() && BYTE(CAPTURE_TYPE)==rate->format->raw_type &&
             carry_preview_shutter(rate,selected))) &&
            (!preview || preview_available(rate))) {
            if (preview && !owns_preview) {
                const int still_slow=draining && active_unit==TV_UNIT && active_tv<=TV_20*8u;
                preview_stock_unit=still_slow ? (timing.unit ? timing.unit : TV_UNIT) : active_unit;
                preview_stock_tv=still_slow ? (timing.unit ? timing.tv : rate->stock_tv) : active_tv;
            }
            const int preview_restore=preview_path && owns_preview && !preview;
            copy[2]=(copy[2]&0xffff0000u)|(preview_restore ? preview_stock_unit :
                                           applying || preview_path || !phase ? TV_UNIT : timing.unit);
            copy[3]=applying || preview || carried ? selected*8u : preview_restore ? preview_stock_tv :
                    phase ? timing.tv : rate->stock_tv;
            request=copy;
        } else applying=carried=0;
    }
    if (applying) __atomic_store_n(&timing.slow_started,1u,__ATOMIC_RELEASE);
    const u32 rc=CALL(NATIVE_TIMING,u32,const volatile u32 *)(request);
    if (preview && request==copy && !rc)
        __atomic_store_n(&preview_rate,rate,__ATOMIC_RELEASE);
    else if (!preview && !carried && was_preview && !rc && (preview_path || stock_period(rate,measured_period())))
        __atomic_store_n(&preview_rate,0,__ATOMIC_RELEASE);
    if (applying) {
        __atomic_store_n(&timing.slow_status,rc,__ATOMIC_RELEASE);
        if (!rc) TRACE(checkpoint,REC_TIMING_APPLIED);
    } else if (phase==RESTORE && request==copy && !rc)
        __atomic_store_n(&timing.restored,1u,__ATOMIC_RELEASE);
    return rc;
}

static int install_timing(void)
{
    /* Intercept only the Tv request. SysC still dispatches every native event
     * in order, including mode changes delivered together with timing. */
    static const struct z72_inline_site site={
        .site=0x1026c790u,.original=0xf99df06du,.continuation=0xfd1ef7ffu,.island=0x100fffe8u
    };
    if (!timing_installed)
        timing_installed=z72_inline_call_install(&site,(u32)live_timing)==Z72_INLINE_READY;
    return timing_installed;
}

static u32 post_timing(const struct movie_rate *rate)
{
    if (!timing_installed || !valid_event_target(rate)) return 0xffffffffu;
    return CALL(0x103606e5u,u32,u32,u32)(SENSOR_EVENTS,TIMING_EVENT);
}

static int post_preview(const struct movie_rate *rate)
{
    if (timing_installed && preview_window() && preview_type(rate) && timing_task_ready() &&
        valid_preview_timing(rate,BYTE(SENSOR_REQUEST+0x24u),BYTE(SENSOR_REQUEST+0x38u),0))
        return !CALL(0x103606e5u,u32,u32,u32)(SENSOR_EVENTS,TIMING_EVENT);
    return 0;
}

static int restore_preview(const struct movie_rate *rate)
{
    if (manual_movie() && preview_window() && preview_type(rate) &&
        valid_preview_timing(rate,BYTE(SENSOR_REQUEST+0x24u),BYTE(SENSOR_REQUEST+0x38u),0)) {
        post_preview(rate);
        return 0;
    }
    __atomic_store_n(&preview_rate,0,__ATOMIC_RELEASE);
    return 1;
}

static void sync_preview(void)
{
    static u32 last_post;
    const struct movie_rate *rate=__atomic_load_n(&range_rate,__ATOMIC_ACQUIRE);
    const struct movie_rate *previous=__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE);
    const u32 now=tick();
    if (now-last_post<250u || !preview_window()) return;
    if (previous && (previous!=rate || !preview_available(previous))) {
        last_post=now;
        restore_preview(previous);
        return;
    }
    if (!rate) return;
    const u32 selected=supported_shutter(rate);
    if (!previous && selected==NO_SLOW_TV) return;
    if (preview_available(rate) && (selected==NO_SLOW_TV || !sensor_shutter_matches(rate,selected)) &&
        post_preview(rate)) last_post=now;
}

static int video_stalled(u32 applied_at)
{
    const u32 last=__atomic_load_n(&output.last_frame_ms,__ATOMIC_ACQUIRE);
    const u32 now=tick();
    /* Give the first full exposure time to reach the graph. */
    return now-applied_at>1250u &&
        (!__atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE) || (int)(now-last)>1250) &&
        last==__atomic_load_n(&output.last_frame_ms,__ATOMIC_ACQUIRE);
}

static int live_failed(u32 reason)
{
    TRACE(live_failure_ms,WORD(RECORDED_MS));
    TRACE(live_failure,reason);
    return VIDEO_FAILED;
}

static int wait_for_video(u32 duration,int active)
{
    const u32 start=tick();
    u32 last_check=start-100u,last_post=start,retry_since=start;
    u32 selected=supported_shutter(clip_rate);
    do {
        if (powering_off() || !recording()) return VIDEO_STOPPED;
        if (!target_sensor()) {
            if (stopping()) return VIDEO_STOPPED;
            return active ? live_failed(LIVE_SENSOR) : VIDEO_FAILED;
        }
        if (active) {
            isp_early_poll();
            if (__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE)) return live_failed(LIVE_QUEUE);
            if (WORD(GRAPH_SLOT)!=(u32)video_graph || !owns_codec() || !codec_accepts_input() ||
                (vfr_active() && !vfr_owns_hooks())) return stopping() ? VIDEO_STOPPED : live_failed(LIVE_HOOKS);
            if (video_stalled(start)) return stopping() ? VIDEO_STOPPED : live_failed(LIVE_STALLED);
            const u32 now=tick();
            if (!stopping() && now-last_check>=100u) {
                last_check=now;
                const u32 current=supported_shutter(clip_rate);
                if (current!=selected) {
                    isp_early.paused=1u;
                    isp_early_retire_row();
                    selected=current;
                    TRACE(last_selection,selected);
                    TRACE(last_selection_ms,WORD(RECORDED_MS));
                    retry_since=now;
                    last_post=now-250u;
                }
                if (sensor_shutter_matches(clip_rate,selected)) {
                    /* A later native timing refresh gets its own recovery window. */
                    retry_since=now;
                    if (selected!=NO_SLOW_TV) TRACE(period_us,measured_period());
                } else {
                    if (now-retry_since>=1500u) return live_failed(LIVE_TIMING);
                    if (now-last_post>=250u) {
                        last_post=now;
                        TRACE(last_retry_ms,WORD(RECORDED_MS));
                        TRACE(last_retry_result,post_timing(clip_rate));
                        __atomic_add_fetch(&trace.timing_retries,1u,__ATOMIC_RELAXED);
                    }
                }
            }
        }
        sleep_ms(10);
    } while (!duration || tick()-start<duration);
    return VIDEO_OK;
}

static int stock_recording_timing(void)
{
    return valid_event_target(clip_rate) && stock_period(clip_rate,WORD(SENSOR_PERIOD)) &&
           stock_period(clip_rate,measured_period());
}

static int carried_recording_timing(void)
{
    if (!valid_event_target(clip_rate)) return 0;
    const u32 tv=supported_shutter(clip_rate);
    return carry_preview_shutter(clip_rate,tv) && sensor_shutter_matches(clip_rate,tv);
}

static int encoder_ready(u32 retired,int variable)
{
    if (stopping() || BYTE(CODEC_STATE)!=2u || BYTE(CODEC_INPUT_MODE)) return 0;
    const u32 slot=codec_handler_slot();
    if (!slot || WORD(slot)!=CODEC_NOTICE) return 0;
    if (!variable) return __atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE)!=0u;
    const u32 completed=WORD(CODEC_RETIRED);
    return WORD(RECORDED_MS) && completed>=retired && completed-retired>=3u;
}

static int recording_graph_ready(u32 recorded,int variable)
{
    /* The audio writer can drain between sparse batches after it has sent
     * the first video bundle to the muxer. */
    return __atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE)>=(variable ? 3u : 1u) &&
           !__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE) && WORD(GRAPH_SLOT)==(u32)video_graph &&
           owns_codec() && codec_accepts_input() &&
           (!variable || (WORD(RECORDED_MS)>recorded &&
            (vfr.preview_start && vfr.audio_mode ? __atomic_load_n(&vfr.video_written,__ATOMIC_ACQUIRE) :
             WORD(VFR_AUDIO_VIDEO_COUNT))));
}

static int run_capture(void)
{
    const int variable=vfr_active();
    if (!variable) CALL(0x10361035u,void,void *,u32)(&output,sizeof(output));
    timing.unit=timing.tv=0;
    timing.restored=timing.slow_started=0;
    timing.slow_status=0;

    const u32 armed=tick();
    u32 last_post=armed-250u;
    while (!powering_off() && !recorder_stopping() && !target_recording() && tick()-armed<3000u) {
        const u32 now=tick();
        /* Preview ownership can end before the sensor consumes the REC
         * selector. Repost only the native request for this running clip. */
        if (!vfr_setup_failed && now-last_post>=250u && BYTE(CAPTURE_TYPE)==clip_rate->format->raw_type &&
            !sensor_mode_matches(clip_rate) && timing_installed && recording_request_ready(clip_rate) &&
            (__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE)==clip_rate ||
             (variable && recording() && recording_source_matches() && manual_movie()))) {
            last_post=now;
            __atomic_add_fetch(&trace.startup_posts,1u,__ATOMIC_RELAXED);
            CALL(0x103606e5u,u32,u32,u32)(SENSOR_EVENTS,TIMING_EVENT);
        }
        sleep_ms(20);
    }
    if (recorder_stopping()) return CAPTURE_FINISHED;
    /* On failed VFR setup the worker can now return a carried exposure
     * to stock timing with the native recording task running. */
    if (powering_off() || vfr_setup_failed) return CAPTURE_FAILED;
    if (!target_recording()) {
        trace_startup_timeout();
        return CAPTURE_FAILED;
    }
    TRACE(startup_slots_match,z72_raw_slots_match());
    TRACE(checkpoint,REC_TARGET);

    if (!install_timing() || !install_graph()) return CAPTURE_FAILED;
    TRACE(checkpoint,REC_GRAPH);

    const u32 recorded_before=WORD(RECORDED_MS);
    __atomic_store_n(&output.enabled,1u,__ATOMIC_RELEASE);

    /* A mode initialization can supersede the first carried request. */
    const u32 started=tick();
    const int preview_start=variable && vfr.preview_start;
    /* At 1/4 s the first input takes about five exposure periods. */
    const u32 startup_budget=preview_start ? 8000u : 3000u;
    if (preview_start && vfr.audio_mode && !__atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE) &&
        allocate_repeats())
        __atomic_store_n(&vfr.prefix_ready,1u,__ATOMIC_RELEASE);
    u32 retired=WORD(CODEC_RETIRED);
    last_post=started-250u;
    while (!powering_off() && !recorder_stopping() && target_recording() && tick()-started<startup_budget) {
        const u32 completed=WORD(CODEC_RETIRED);
        if (completed<retired) retired=completed;
        const int carried=carried_recording_timing();
        if ((carried || stock_recording_timing()) && encoder_ready(retired,variable)) break;
        if (!carried && (preview_start || !stock_period(clip_rate,measured_period())) && tick()-last_post>=250u) {
            last_post=tick();
            post_timing(clip_rate);
        }
        if (wait_for_video(20u,0)!=VIDEO_OK)
            return recorder_stopping() ? CAPTURE_FINISHED : CAPTURE_FAILED;
    }
    if (recorder_stopping()) return CAPTURE_FINISHED;
    if (__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE)==clip_rate && stock_period(clip_rate,measured_period()))
        __atomic_store_n(&preview_rate,0,__ATOMIC_RELEASE);
    if (powering_off() || !target_recording() ||
        (!stock_recording_timing() && !carried_recording_timing()) || !encoder_ready(retired,variable))
        return CAPTURE_FAILED;
    TRACE(checkpoint,REC_READY);

    const u32 ready_ms=WORD(RECORDED_MS);
    codec_state=BYTE(CODEC_STATE);
    codec_input_mode=BYTE(CODEC_INPUT_MODE);
    const u32 codec_slot=codec_handler_slot();

    if (codec_input_mode || !codec_accepts_input() || !codec_slot || WORD(codec_slot)!=CODEC_NOTICE)
        return CAPTURE_FAILED;
    if (!variable) {
        TRACE(checkpoint,REC_ALLOCATE);
        if (!allocate_repeats()) return CAPTURE_FAILED;
    }
    TRACE(checkpoint,REC_BUFFERS);

    if (stopping()) return CAPTURE_FINISHED;
    if (powering_off() || !target_recording() || WORD(RECORDED_MS)<ready_ms || !install_codec())
        return CAPTURE_FAILED;
    TRACE(checkpoint,REC_CODEC);

    const u32 graph_start=tick();
    const u32 graph_budget=variable ? 3000u : 1000u;
    while (!stopping() && !recording_graph_ready(recorded_before,variable) && tick()-graph_start<graph_budget) {
        if (wait_for_video(20u,0)!=VIDEO_OK) return stopping() ? CAPTURE_FINISHED : CAPTURE_FAILED;
    }
    if (stopping()) return CAPTURE_FINISHED;
    if (powering_off() || !target_recording() || !recording_graph_ready(recorded_before,variable)) return CAPTURE_FAILED;

    const int carried=carried_recording_timing();
    timing.unit=carried ? TV_UNIT : HALF(SENSOR+0x0cu);
    timing.tv=carried ? clip_rate->stock_tv : WORD(SENSOR+0x10u);
    if ((!carried && !stock_recording_timing()) || !timing.unit || timing.unit>=0x8000u || (int)timing.tv<=0)
        return CAPTURE_FAILED;

    TRACE(carried,carried);
    TRACE(apply_recorded_ms,WORD(RECORDED_MS));
    TRACE(checkpoint,REC_TIMING_POST);
    if (variable && carried) __atomic_store_n(&timing.slow_started,1u,__ATOMIC_RELEASE);
    __atomic_store_n(&timing.phase,APPLY,__ATOMIC_RELEASE);
    __atomic_store_n(&preview_rate,0,__ATOMIC_RELEASE);
    isp_early_begin();
    const u32 post=post_timing(clip_rate);
    TRACE(post_status,post);
    const int end=post ? (stopping() ? VIDEO_STOPPED : VIDEO_FAILED) : wait_for_video(0u,1);
    isp_early_end();
    if (powering_off()) {
        __atomic_store_n(&timing.phase,IDLE,__ATOMIC_RELEASE);
        return CAPTURE_FINISHED;
    }
    if (end==VIDEO_STOPPED && !__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE) &&
        WORD(GRAPH_SLOT)==(u32)video_graph && !__atomic_load_n(&timing.slow_status,__ATOMIC_ACQUIRE))
        return CAPTURE_FINISHED;

    const u32 restore_start=tick();
    __atomic_store_n(&timing.phase,RESTORE,__ATOMIC_RELEASE);
    int restored=0;
    last_post=restore_start-250u;
    do {
        const u32 now=tick();
        if ((__atomic_load_n(&timing.restored,__ATOMIC_ACQUIRE) || !recording()) &&
            sensor_mode_matches(clip_rate) && stock_period(clip_rate,measured_period()) &&
            (supported_shutter(clip_rate)==NO_SLOW_TV || same_tv(HALF(SENSOR+0x0cu),WORD(SENSOR+0x10u)))) {
            restored=1;
            break;
        }
        if (powering_off()) break;
        if (now-last_post>=250u && valid_event_target(clip_rate)) {
            post_timing(clip_rate);
            last_post=now;
        }
        if (!BYTE(RAW_MOVIE_PHASE) && !BYTE(RAW_ENCODER_PHASE) && !sensor_mode_matches(clip_rate)) break;
        sleep_ms(20);
    } while (tick()-restore_start<1250u);
    __atomic_store_n(&timing.phase,IDLE,__ATOMIC_RELEASE);
    return __atomic_load_n(&timing.slow_started,__ATOMIC_ACQUIRE) && !restored ?
        CAPTURE_RESTORE_FAILED : CAPTURE_FAILED;
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (__atomic_load_n(&capture,__ATOMIC_ACQUIRE)==CAPTURE_REQUESTED) {
            __atomic_store_n(&capture,CAPTURE_RUNNING,__ATOMIC_RELEASE);
            int result=run_capture();
            TRACE(graph_frames,__atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE));
            TRACE(timing_status,__atomic_load_n(&timing.slow_status,__ATOMIC_ACQUIRE));
            /* Keep native timing and the graph through a normal stop. */
            const int carry=__atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)==APPLY;
            if (!carry && (!powering_off() || !vfr_active()))
                __atomic_store_n(&output.enabled,0u,__ATOMIC_RELEASE);
            if (!carry && result!=CAPTURE_FINISHED && !powering_off() && !stopping() && recording() &&
                (__atomic_load_n(&preview_rate,__ATOMIC_ACQUIRE)==clip_rate ||
                 (clip_rate->format==&uhd && clip_tv!=NO_SLOW_TV && !stock_period(clip_rate,measured_period())))) {
                __atomic_store_n(&preview_rate,0,__ATOMIC_RELEASE);
                post_timing(clip_rate);
            }
            __atomic_store_n(&capture,CAPTURE_DRAINING,__ATOMIC_RELEASE);
            while (BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE)) {
                isp_early_poll();
                if (!powering_off()) sync_preview();
                sleep_ms(50);
            }
            isp_early_end();
            /* Close entry before checking for a graph callback already in flight. */
            __atomic_store_n(&output.enabled,0u,__ATOMIC_SEQ_CST);
            while (__atomic_load_n(&output.active,__ATOMIC_ACQUIRE)) sleep_ms(10);
            __atomic_store_n(&timing.phase,IDLE,__ATOMIC_RELEASE);
            uninstall_graph();
            uninstall_codec();
            if (repeat_count && !release_repeats()) result=CAPTURE_RESTORE_FAILED;
            if (vfr_active() && !__atomic_load_n(&vfr.mux_written,__ATOMIC_ACQUIRE) && result==CAPTURE_FINISHED)
                result=CAPTURE_FAILED;
            TRACE(result,result);
            if (result==CAPTURE_RESTORE_FAILED) __atomic_store_n(&capture_fault,1u,__ATOMIC_RELEASE);
            if (!powering_off()) {
                /* A failed attempt can fall back to stock recording without
                 * discarding the user's dial setting for the next live view. */
                if (result==CAPTURE_RESTORE_FAILED && slow_selection()!=NO_SLOW_TV)
                    CALL(0x106342dfu,u32,u32,u32)(MOVIE_TV,stock_count ? stock_values[0] : TV_25);
                sync_preview();
            }
            __atomic_store_n(&vfr.active,0u,__ATOMIC_RELEASE);
            vfr_release_tables();
            __atomic_store_n(&capture,CAPTURE_IDLE,__ATOMIC_RELEASE);
        }
        if (!powering_off()) {
            sync_range();
            sync_preview();
        }
        sleep_ms(40u);
    }
}

static int start_worker(void)
{
    if (powering_off()) return 0;
    if (worker_running) return 1;
    if (!(int)task_control[0]) {
        const u32 *source=CALL(0x103d3dffu,const u32 *,u32)(0x10005u);
        const u32 address=(u32)source;
        if ((address&3u) || !((address>=0x10020000u && address<=0x12497b78u-sizeof(task_descriptor)) ||
            (address>=0xb1800000u && address<=0xb5f00000u-sizeof(task_descriptor)))) return 0;
        for (u32 i=0;i<7u;++i) task_descriptor[i]=source[i];
        task_descriptor[0]=(task_descriptor[0]&~255u)|2u;
        task_descriptor[2]=8192u;
        task_descriptor[6]&=0xffffu;
        CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task_control,worker,task_descriptor);
    }
    worker_running=(int)task_control[0]>0 && !CALL(0x103606dfu,int,void *)(task_control);
    return worker_running;
}

static int slow_shutter_ready(void)
{
    return WORD(0x11901f2cu)==SHOOTING_MODE && HALF(NATIVE_TIMING&~1u)==0xe92du &&
        HALF(0x103606e4u)==0x3020u && WORD(0x101011f4u)==0x4615b538u &&
        z72_property_reader_ready() && HALF(0x1010142eu)==0xb508u &&
        HALF(0x106342deu)==0xb510u && shutter_hud_ready();
}

int z72_slow_shutter_set(u32 on,int persist)
{
    if (powering_off() || BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE)) return 0;
    const int enable=on && !z72_slow_shutter_enabled();
    if (enable && !z72_movie_mode_claim(Z72_MOVIE_SLOW)) return 0;
    if ((on && (!slow_shutter_ready() || __atomic_load_n(&capture_fault,__ATOMIC_ACQUIRE) ||
                !start_worker())) || (persist && !z72_slow_shutter_save_settings(on))) {
        if (enable) z72_movie_mode_release(Z72_MOVIE_SLOW);
        return 0;
    }
    __atomic_store_n(&enabled,on,__ATOMIC_RELEASE);
    if (!on) z72_movie_mode_release(Z72_MOVIE_SLOW);
    return 1;
}

u32 z72_slow_shutter_enabled(void)
{
    return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE);
}

/* Both callbacks are dispatched only while this clip uses variable frame timing. */
const struct z72_movie_timing z72_slow_timing={
    .active=vfr_active,
    .record=vfr_audio_task,
    .finish=z72_slow_shutter_mux,
};
