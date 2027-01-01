/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"

enum { OG_TRACE_SENSOR_BEGIN, OG_TRACE_SENSOR_END, OG_TRACE_RECORD_CHECK, OG_TRACE_REPLAY_RESULT };
enum { OG_CHECK_READY, OG_CHECK_WAIT, OG_CHECK_MODE, OG_CHECK_BUFFERS, OG_CHECK_FRAMES,
       OG_CHECK_PHASE, OG_CHECK_STOP, OG_CHECK_PROFILE, OG_CHECK_SLOTS, OG_CHECK_RESOURCE };

enum { OG_TRACE_SAMPLES=12u };
static u32 og_trace_count;
enum { OG_MESH_STANDBY, OG_MESH_RECORD };
static u32 og_mesh_hook,og_mesh_step[2],og_metadata_hook,og_isp_calibration_hook;
static u32 og_isp_aux_source_hook,og_isp_aux_sflt_hook;
static u32 og_af_draw_hook;

struct og_trace_sample {
    u32 sequence, point, value, time_us, stage, wide, frames, raster, sensor_mode, sensor_period, capture_class;
    u32 movie_phase, encoder_phase, pending, submitted, readout_height, sync_height;
};
static struct og_trace_sample og_trace[OG_TRACE_SAMPLES];

enum {
    OG_REC_START_US, OG_REC_STOP_US, OG_REC_FINISH_US, OG_REC_TASK_EVENTS, OG_REC_FIRST_STOP_EVENTS,
    OG_REC_ENCODER_DETAIL_A, OG_REC_ENCODER_DETAIL_B, OG_REC_CODEC_STOP_EVENTS,
    OG_REC_FRESH, OG_REC_REPEAT, OG_REC_NO_SLOT, OG_REC_COPY_FAILED, OG_REC_COPY_TIMEOUT, OG_REC_COPY_RECOVERED,
    OG_REC_BAND_TIMEOUT, OG_REC_BAND_MAX_US, OG_REC_BAND_GAIN, OG_REC_BAND_CB, OG_REC_BAND_CR,
    OG_REC_INPUT_QUEUE_FULL, OG_REC_INPUT_QUEUE_FULL_US,
    OG_REC_OUTPUT_NOTICES, OG_REC_LAST_OUTPUT_US, OG_REC_OUTPUT_FAILURE_EVENT,
    OG_REC_OUTPUT_REJECTED_US, OG_REC_OUTPUT_STATUS, OG_REC_OUTPUT_PAYLOAD,
    OG_REC_OUTPUT_FRAMES, OG_REC_OUTPUT_NALS, OG_REC_OUTPUT_NAL_TYPES,
    OG_REC_OUTPUT_AUD_BYTES, OG_REC_OUTPUT_AUD_ADDRESS, OG_REC_OUTPUT_VCL_BYTES,
    OG_REC_METADATA_READS, OG_REC_METADATA_INVALID, OG_REC_METADATA_RECOVERED,
    OG_REC_METADATA_BASE, OG_REC_METADATA_BAD_ADDRESS,
    OG_REC_LAYOUT_APPLIED, OG_REC_MUX_HEADER, OG_REC_ISP_FLAGS, OG_REC_ISP_TOP,
    OG_REC_ISP_ROWS, OG_REC_ISP_CALIBRATION_SOURCE_ROWS, OG_REC_ISP_VERTICAL_LAST_NODE,
    OG_REC_ISP_VERTICAL_ROM, OG_REC_ISP_VERTICAL_BANKS,
    OG_REC_ISP_AUX_SOURCE_ROWS, OG_REC_ISP_AUX_ROWS, OG_REC_ISP_AUX_HALF_ROWS,
    OG_REC_ISP_AUX_COMMANDS,
    OG_REC_RELEASE_INVALID,
    OG_REC_POOL_SLOTS,
    OG_REC_RASTER_SECONDARY_OK,
    OG_REC_STOP_PADDING,
    OG_REC_FIELDS
};
static u32 og_record_trace[OG_REC_FIELDS];

static void og_trace_record_time(u32 field)
{
    if (!load(&og_record_trace[field])) store(&og_record_trace[field],clock_us());
}

/* The sensor task publishes snapshots. Export can run on the GUI task. */
static void og_trace_sample(u32 point,u32 value)
{
    const u32 count=load(&og_trace_count);
    struct og_trace_sample *sample=&og_trace[count%OG_TRACE_SAMPLES];
    __atomic_exchange_n(&sample->sequence,0u,__ATOMIC_ACQ_REL);
#define FIELD(name,source) __atomic_store_n(&sample->name,(source),__ATOMIC_RELAXED)
    FIELD(point,point);
    FIELD(value,value);
    FIELD(time_us,clock_us());
    FIELD(stage,load(&state));
    FIELD(wide,load(&wide_input));
    FIELD(frames,load(&view_frames));
    FIELD(raster,geometry());
    FIELD(sensor_mode,BYTE(SENSOR_MODE));
    FIELD(sensor_period,WORD(SENSOR_PERIOD));
    FIELD(capture_class,load(&replay_class));
    FIELD(movie_phase,BYTE(RAW_MOVIE_PHASE));
    FIELD(encoder_phase,BYTE(RAW_ENCODER_PHASE));
    FIELD(pending,WORD(PENDING_STOP));
    FIELD(submitted,WORD(SUBMITTED));
    FIELD(readout_height,HALF(READOUT_HEIGHT));
    FIELD(sync_height,WORD(SYNC_HEIGHT));
#undef FIELD
    store(&sample->sequence,count+1u);
    store(&og_trace_count,count+1u);
}


static void og_isp_ring_collect(struct z72_diagnostic_log *log);

static void og_trace_collect(struct z72_diagnostic_log *log)
{
    static const char *const points[]={"sensor_begin","sensor_end","record_check","record_replay"};
    static const char *const checks[]={"ready","wait","mode","buffers","standby_frames",
                                       "record_phase","input_stop","sensor_profile","raw_slots","window_resource"};
    static const char *const recording[OG_REC_FIELDS]={
        [OG_REC_START_US]="record_start_us", [OG_REC_STOP_US]="record_stop_us", [OG_REC_FINISH_US]="record_finish_us",
        [OG_REC_TASK_EVENTS]="record_task_events", [OG_REC_FIRST_STOP_EVENTS]="record_first_stop_events",
        [OG_REC_ENCODER_DETAIL_A]="encoder_detail_a", [OG_REC_ENCODER_DETAIL_B]="encoder_detail_b",
        [OG_REC_CODEC_STOP_EVENTS]="codec_stop_events", [OG_REC_FRESH]="record_inputs_fresh",
        [OG_REC_REPEAT]="record_inputs_repeated", [OG_REC_NO_SLOT]="record_no_free_slot",
        [OG_REC_COPY_FAILED]="record_copy_failed", [OG_REC_COPY_TIMEOUT]="record_copy_timeout",
        [OG_REC_COPY_RECOVERED]="record_copy_recovered",
        [OG_REC_BAND_TIMEOUT]="record_band_timeout", [OG_REC_BAND_MAX_US]="record_band_max_us",
        [OG_REC_BAND_GAIN]="record_band_gain_x32", [OG_REC_BAND_CB]="record_band_cb_bias",
        [OG_REC_BAND_CR]="record_band_cr_bias",
        [OG_REC_INPUT_QUEUE_FULL]="record_input_queue_full",
        [OG_REC_INPUT_QUEUE_FULL_US]="record_first_input_queue_full_us",
        [OG_REC_OUTPUT_NOTICES]="codec_output_notices", [OG_REC_LAST_OUTPUT_US]="codec_last_output_us",
        [OG_REC_OUTPUT_FAILURE_EVENT]="codec_failure_notice", [OG_REC_OUTPUT_REJECTED_US]="codec_output_rejected_us",
        [OG_REC_OUTPUT_STATUS]="codec_rejected_output_status", [OG_REC_OUTPUT_PAYLOAD]="codec_rejected_output_payload",
        [OG_REC_OUTPUT_FRAMES]="codec_rejected_group_frames", [OG_REC_OUTPUT_NALS]="codec_rejected_frame_nals",
        [OG_REC_OUTPUT_NAL_TYPES]="codec_rejected_frame_nal_types",
        [OG_REC_OUTPUT_AUD_BYTES]="codec_rejected_aud_bytes", [OG_REC_OUTPUT_AUD_ADDRESS]="codec_rejected_aud_address",
        [OG_REC_OUTPUT_VCL_BYTES]="codec_rejected_vcl_bytes",
        [OG_REC_METADATA_READS]="codec_metadata_reads", [OG_REC_METADATA_INVALID]="codec_metadata_invalid",
        [OG_REC_METADATA_RECOVERED]="codec_metadata_recovered",
        [OG_REC_METADATA_BASE]="codec_metadata_base",
        [OG_REC_METADATA_BAD_ADDRESS]="codec_metadata_first_invalid_address",
        [OG_REC_LAYOUT_APPLIED]="og_encoder_configured", [OG_REC_MUX_HEADER]="og_mux_header_written",
        [OG_REC_ISP_FLAGS]="record_isp_flags", [OG_REC_ISP_TOP]="record_isp_top",
        [OG_REC_ISP_ROWS]="record_isp_rows",
        [OG_REC_ISP_CALIBRATION_SOURCE_ROWS]="record_isp_calibration_source_rows",
        [OG_REC_ISP_VERTICAL_LAST_NODE]="record_isp_vertical_last_node",
        [OG_REC_ISP_VERTICAL_ROM]="record_isp_vertical_rom",
        [OG_REC_ISP_VERTICAL_BANKS]="record_isp_vertical_banks",
        [OG_REC_ISP_AUX_SOURCE_ROWS]="record_isp_aux_source_rows",
        [OG_REC_ISP_AUX_ROWS]="record_isp_aux_sflt_rows",
        [OG_REC_ISP_AUX_HALF_ROWS]="record_isp_aux_sflt_half_rows",
        [OG_REC_ISP_AUX_COMMANDS]="record_isp_aux_sflt_commands",
        [OG_REC_RELEASE_INVALID]="record_codec_release_invalid",
        [OG_REC_POOL_SLOTS]="record_native_pool_slots",
        [OG_REC_RASTER_SECONDARY_OK]="record_raster_secondary_recovered",
        [OG_REC_STOP_PADDING]="record_inputs_stop_padding",
    };
    for (u32 i=0;i<OG_REC_FIELDS;++i)
        z72_diagnostics_u32(log,recording[i],load(&og_record_trace[i]));
    og_isp_ring_collect(log);
    const u32 preferred=load(&og_preference);
    z72_diagnostics_u32(log,"selected_fps",og_rates[preferred].label);
    z72_diagnostics_u32(log,"active_fps",og_selected_stage(load(&state)) ? og_active_rate()->label : 0u);
    z72_diagnostics_u32(log,"codec_metadata_hook",load(&og_metadata_hook));
    z72_diagnostics_u32(log,"lcd_af_draw_hook",load(&og_af_draw_hook));
    z72_diagnostics_u32(log,"isp_mesh_hook",load(&og_mesh_hook));
    z72_diagnostics_u32(log,"isp_calibration_hook",load(&og_isp_calibration_hook));
    z72_diagnostics_u32(log,"isp_aux_source_hook",load(&og_isp_aux_source_hook));
    z72_diagnostics_u32(log,"isp_aux_sflt_hook",load(&og_isp_aux_sflt_hook));
    z72_diagnostics_u32(log,"isp_mesh_standby_step",load(&og_mesh_step[OG_MESH_STANDBY]));
    z72_diagnostics_u32(log,"isp_mesh_record_step",load(&og_mesh_step[OG_MESH_RECORD]));

    const u32 count=load(&og_trace_count);
    const u32 first=count>OG_TRACE_SAMPLES ? count-OG_TRACE_SAMPLES : 0u;
    for (u32 i=first;i<count;++i) {
        /* Keep the shared diagnostic export bounded after a burst. */
        if (og_burst(load(&og_active_choice)) && i!=first && i+1u<count) continue;
        const struct og_trace_sample *sample=&og_trace[i%OG_TRACE_SAMPLES];
        if (load(&sample->sequence)!=i+1u) continue;
        struct og_trace_sample snapshot;
#define FIELD(name) snapshot.name=load(&sample->name)
        FIELD(point); FIELD(value); FIELD(time_us); FIELD(stage); FIELD(wide); FIELD(frames);
        FIELD(raster); FIELD(sensor_mode); FIELD(sensor_period); FIELD(capture_class); FIELD(movie_phase); FIELD(encoder_phase);
        FIELD(pending); FIELD(submitted); FIELD(readout_height); FIELD(sync_height);
#undef FIELD
        __atomic_thread_fence(__ATOMIC_ACQ_REL);
        if (load(&sample->sequence)!=i+1u) continue;
        z72_diagnostics_u32(log,"sample",i+1u);
        z72_diagnostics_text(log,"point",points[snapshot.point]);
        if (snapshot.point==OG_TRACE_RECORD_CHECK)
            z72_diagnostics_text(log,"check",checks[snapshot.value]);
        else
            z72_diagnostics_u32(log,"value",snapshot.value);
#define FIELD(name) z72_diagnostics_u32(log,#name,snapshot.name)
        FIELD(time_us); FIELD(stage); FIELD(wide); FIELD(frames); FIELD(raster);
        FIELD(sensor_mode); FIELD(sensor_period); FIELD(capture_class); FIELD(movie_phase); FIELD(encoder_phase);
        FIELD(pending); FIELD(submitted); FIELD(readout_height); FIELD(sync_height);
#undef FIELD
    }
}

static const struct z72_diagnostics_source og_diagnostics={"open_gate",og_trace_collect};
