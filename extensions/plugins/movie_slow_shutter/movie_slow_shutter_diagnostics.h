/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"

enum {
    REC_START=1, REC_ARMED, REC_TARGET, REC_GRAPH, REC_READY, REC_ALLOCATE, REC_BUFFERS,
    REC_CODEC, REC_TIMING_POST, REC_TIMING_APPLIED
};
enum {
    MUX_NOT_REACHED, MUX_CONTEXT, MUX_FORMAT, MUX_SAMPLES, MUX_UNWRITTEN_TIME,
    MUX_AUDIO, MUX_FRAME_INTERVAL, MUX_TAIL, MUX_NATIVE_FAILED, MUX_WRITTEN
};
enum {
    LIVE_SENSOR=1, LIVE_QUEUE, LIVE_HOOKS, LIVE_STALLED, LIVE_TIMING
};

static struct {
    u32 checkpoint, start_events, arguments, tv, post_status, timing_status,
        period_us, graph_frames, buffers_allocated, carried, apply_recorded_ms, result;
    u32 mux_status, mux_submitted, mux_samples, mux_first_frame, mux_sample_flags,
        mux_audio_samples, mux_elapsed_ms, mux_video_ticks, mux_frame, mux_interval_ms,
        mux_writer_events;
    u32 native_limit_ms, storage_budget_mib, storage_used_mib, stop_condition;
    u32 live_failure, live_failure_ms, timing_retries, last_retry_ms, last_retry_result;
    u32 last_selection_ms, last_selection;
    u32 clip_number, startup_posts, startup_slots_match, startup_timeout;
    u32 preview_start, first_input_ms, first_period_us, first_bundle;
    u32 start_repeats, start_spread_ms;
    u32 startup_recording, startup_manual, startup_type, startup_pending, startup_layout;
    u32 startup_num, startup_den, startup_mode, startup_rate, startup_policy, request_rate, request_policy;
} trace;

#define TRACE(field,value) __atomic_store_n(&trace.field,(value),__ATOMIC_RELAXED)

static void collect_trace(struct z72_diagnostic_log *log)
{
#define FIELD(field) z72_diagnostics_u32(log,#field,__atomic_load_n(&trace.field,__ATOMIC_RELAXED))
    z72_slow_shutter_collect_settings(log);
    z72_diagnostics_u32(log,"enabled",z72_slow_shutter_enabled());
    z72_diagnostics_u32(log,"capture_fault",__atomic_load_n(&capture_fault,__ATOMIC_ACQUIRE));
    z72_diagnostics_u32(log,"encoder_hook",WORD(ENCODER_SLOT)==(u32)encoder_task);
    FIELD(clip_number);
    FIELD(preview_start);
    FIELD(first_input_ms);
    FIELD(first_period_us);
    FIELD(first_bundle);
    FIELD(start_repeats);
    FIELD(start_spread_ms);
    FIELD(startup_posts);
    FIELD(startup_slots_match);
    FIELD(startup_timeout);
    if (__atomic_load_n(&trace.startup_timeout,__ATOMIC_RELAXED)) {
        FIELD(startup_recording);
        FIELD(startup_manual);
        FIELD(startup_type);
        FIELD(startup_pending);
        FIELD(startup_layout);
        FIELD(startup_num);
        FIELD(startup_den);
        FIELD(startup_mode);
        FIELD(startup_rate);
        FIELD(startup_policy);
        FIELD(request_rate);
        FIELD(request_policy);
    }
    FIELD(live_failure);
    FIELD(live_failure_ms);
    FIELD(timing_retries);
    FIELD(last_retry_ms);
    FIELD(last_retry_result);
    FIELD(last_selection_ms);
    FIELD(last_selection);
    FIELD(checkpoint);
    FIELD(start_events);
    FIELD(arguments);
    FIELD(tv);
    FIELD(post_status);
    FIELD(timing_status);
    FIELD(period_us);
    FIELD(graph_frames);
    FIELD(buffers_allocated);
    FIELD(carried);
    FIELD(apply_recorded_ms);
    FIELD(result);
    FIELD(mux_status);
    if (__atomic_load_n(&trace.native_limit_ms,__ATOMIC_RELAXED)) {
        FIELD(native_limit_ms);
        FIELD(storage_budget_mib);
        FIELD(storage_used_mib);
        FIELD(stop_condition);
    }
    if (__atomic_load_n(&trace.mux_status,__ATOMIC_RELAXED)) {
        FIELD(mux_submitted);
        FIELD(mux_samples);
        FIELD(mux_first_frame);
        FIELD(mux_sample_flags);
        FIELD(mux_writer_events);
        FIELD(mux_audio_samples);
        FIELD(mux_elapsed_ms);
        FIELD(mux_video_ticks);
        FIELD(mux_frame);
        FIELD(mux_interval_ms);
    }
#undef FIELD
}

const struct z72_diagnostics_source z72_slow_shutter_diagnostics={"movie_slow_shutter",collect_trace};
