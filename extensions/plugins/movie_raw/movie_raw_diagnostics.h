/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"

enum { RAW_WAIT_NO_REC, RAW_WAIT_ENCODER, RAW_WAIT_PROGRESS, RAW_WAIT_VIRTUAL_FILE,
       RAW_WAIT_SOURCE, RAW_PREPARE_OUTPUT, RAW_RECORDING };
enum { RAW_ARM_NOT_ATTEMPTED, RAW_ARM_MOV_CALLBACKS, RAW_ARM_STORAGE_MAP,
       RAW_ARM_WORKER, RAW_ARM_IRQ, RAW_ARM_OK, RAW_ARM_UNSUPPORTED };

static struct {
    u32 rec_requests, request_state, options_at_request, arm_status, wait_stage;
    u32 finished_request, finish_reason, frames_written, file_operation, file_result;
    u32 frame_buffer_request, frame_buffers, general_largest_block, heap_largest_block;
    u32 capture_type, fps_num, fps_den, width, height, progress_ms;
    u32 source_check_ms, source_profile_ok, source_pending_stop, source_control, source_format;
    u32 source_rect_width, source_rect_height, source_stride, source_channel, source_config_stride;
    u32 source_bank_index, source_hw_bank, source_sw_bank;
    u32 source_dma_state, source_dma_index, source_dma_address, source_dma_tail;
    u32 source_irq_samples, source_irq_valid_tails;
    const char *result;
} raw_trace;

#define RAW_TRACE(field,value) __atomic_store_n(&raw_trace.field,(value),__ATOMIC_RELAXED)

static void raw_trace_wait_source(int profile_ok,u32 progress)
{
    const u32 last=load(&raw_trace.source_check_ms);
    if (last && progress-last<1000u) return;

    /* Read the failed source before native stop tears the channel down. */
    struct channel_sample channel;
    read_channel(&channel,PREVIEW,PREVIEW_CONFIG);
    u32 bank=0;
    for (;bank<2u*RAW_SLOT_COUNT;++bank) {
        const u32 expected=z72_raw_slot_address(bank%RAW_SLOT_COUNT);
        if (channel.banks[bank]!=expected || channel.config_banks[bank]!=expected) break;
    }
    RAW_TRACE(source_profile_ok,profile_ok);
    RAW_TRACE(source_pending_stop,WORD(PENDING_STOP));
    RAW_TRACE(source_control,WORD(GEOMETRY+0x2cu));
    RAW_TRACE(source_format,WORD(GEOMETRY+0x14u));
    RAW_TRACE(source_rect_width,WORD(GEOMETRY+0x18u));
    RAW_TRACE(source_rect_height,WORD(GEOMETRY+0x1cu));
    RAW_TRACE(source_stride,channel.stride);
    RAW_TRACE(source_channel,channel.config&255u);
    RAW_TRACE(source_config_stride,channel.config_stride);
    RAW_TRACE(source_bank_index,bank);
    RAW_TRACE(source_hw_bank,bank<2u*RAW_SLOT_COUNT ? channel.banks[bank] : 0);
    RAW_TRACE(source_sw_bank,bank<2u*RAW_SLOT_COUNT ? channel.config_banks[bank] : 0);
    RAW_TRACE(source_dma_state,channel.status[0]);
    RAW_TRACE(source_dma_index,channel.status[1]);
    RAW_TRACE(source_dma_address,channel.status[2]);
    RAW_TRACE(source_dma_tail,channel.status[3]);
    RAW_TRACE(source_check_ms,progress);
}

/* The writer calls this after finish and after the last IRQ sample is published. */
static void raw_trace_irq_source(void)
{
    u32 valid=0;
    for (u32 i=0;i<log.sampled;++i) {
        const struct mode_sample *sample=&log.frames[i];
        const u32 *status=sample->channels[1].status;
        const u32 slot=status[1];
        if (status[0]==3u && slot<RAW_SLOT_COUNT && sample->final_index[1]==slot &&
            status[2]==z72_raw_slot_address(slot) && status[3]==status[2]+z72_mode->tail_offset) ++valid;
    }
    RAW_TRACE(source_irq_samples,log.sampled);
    RAW_TRACE(source_irq_valid_tails,valid);
}

static void raw_trace_request(void)
{
    RAW_TRACE(request_state,load(&state));
    RAW_TRACE(options_at_request,raw_options());
    __atomic_fetch_add(&raw_trace.rec_requests,1u,__ATOMIC_RELAXED);
}

static void raw_trace_collect(struct z72_diagnostic_log *out)
{
    static const char *const stages[]={
        [RAW_WAIT_NO_REC]="no native REC", [RAW_WAIT_ENCODER]="encoder not ready",
        [RAW_WAIT_PROGRESS]="waiting for progress", [RAW_WAIT_VIRTUAL_FILE]="waiting for virtual movie file",
        [RAW_WAIT_SOURCE]="waiting for RAW source", [RAW_PREPARE_OUTPUT]="preparing output",
        [RAW_RECORDING]="recording"
    };
    static const char *const arm_statuses[]={
        [RAW_ARM_NOT_ATTEMPTED]="not attempted", [RAW_ARM_MOV_CALLBACKS]="movie callbacks unavailable",
        [RAW_ARM_STORAGE_MAP]="storage map unavailable", [RAW_ARM_WORKER]="worker unavailable",
        [RAW_ARM_IRQ]="RAW IRQ unavailable", [RAW_ARM_OK]="armed", [RAW_ARM_UNSUPPORTED]="unsupported format"
    };
    const u32 arm=load(&raw_trace.arm_status), stage=load(&raw_trace.wait_stage);
    z72_diagnostics_u32(out,"options",raw_options());
    z72_diagnostics_u32(out,"media_table",WORD(MEDIA_TABLE_SLOT));
    z72_diagnostics_text(out,"arm_status",arm_statuses[arm]);
    z72_diagnostics_text(out,"wait_stage",stages[stage]);
    const char *result=__atomic_load_n(&raw_trace.result,__ATOMIC_RELAXED);
    if (result) z72_diagnostics_text(out,"result",result);
#define FIELD(field) z72_diagnostics_u32(out,#field,load(&raw_trace.field))
    FIELD(rec_requests);
    FIELD(request_state);
    FIELD(options_at_request);
    FIELD(finished_request);
    FIELD(finish_reason);
    FIELD(frames_written);
    FIELD(file_operation);
    FIELD(file_result);
    if (load(&raw_trace.frame_buffer_request)) {
        FIELD(frame_buffer_request);
        FIELD(frame_buffers);
        FIELD(general_largest_block);
        FIELD(heap_largest_block);
    }
    FIELD(capture_type);
    FIELD(fps_num);
    FIELD(fps_den);
    FIELD(width);
    FIELD(height);
    FIELD(progress_ms);
    if (load(&raw_trace.source_check_ms)) {
        FIELD(source_check_ms);
        FIELD(source_profile_ok);
        FIELD(source_pending_stop);
        FIELD(source_control);
        FIELD(source_format);
        FIELD(source_rect_width);
        FIELD(source_rect_height);
        FIELD(source_stride);
        FIELD(source_channel);
        FIELD(source_config_stride);
        FIELD(source_bank_index);
        FIELD(source_hw_bank);
        FIELD(source_sw_bank);
        FIELD(source_dma_state);
        FIELD(source_dma_index);
        FIELD(source_dma_address);
        FIELD(source_dma_tail);
        FIELD(source_irq_samples);
        FIELD(source_irq_valid_tails);
    }
#undef FIELD
}

const struct z72_diagnostics_source z72_movie_raw_diagnostics={"movie_raw",raw_trace_collect};
