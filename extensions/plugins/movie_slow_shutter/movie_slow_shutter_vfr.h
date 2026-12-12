/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_SLOW_SHUTTER_VFR_H
#define Z72_MOVIE_SLOW_SHUTTER_VFR_H

#include "movie_slow_shutter_vfr_dispatch.h"

enum {
    VFR_AUDIO_STATE=0xb1811798u, VFR_AUDIO_STATS=0xb1f59998u,
    VFR_VIDEO_PACKETS=0xb1f59880u, VFR_AUDIO_PACKETS=0xb1f598a4u,
    VFR_AUDIO_VIDEO_COUNT=VFR_AUDIO_STATS+0xa4u,
    VFR_VIDEO_SUBMITTED=0xb1f58f3cu, VFR_VIDEO_STARTED=0xb1f58f40u, VFR_PENDING_SAMPLES=0xb1d4d718u,
    VFR_MUX_WORK=0xb1f58dc8u, VFR_MUX_WORK_OFFSET=0x800u,
    VFR_MUX_POSITION=0x428u, VFR_MUX_FILE_LIMIT=0x4b8u,
    VFR_VOLUME_CONFIG=0xb2982518u, VFR_CLOSE_RESERVE=128u<<20,
    VFR_AAC_PACKET_UNITS=24u, VFR_AAC_UNIT_SAMPLES=1024u,
    VFR_MAX_FRAMES=54000u, VFR_MAX_MS=1802000u, VFR_LIMIT_MS=1799000u,
    VFR_MAX_INTERVAL_MS=1500u, VFR_PRESENTATION_STEP=750u,
    VFR_HEAD_INTERVALS=32u, VFR_BUNDLE_MS=750u
};
enum { VFR_STOP_NATIVE=1, VFR_STOP_DURATION, VFR_STOP_CAPACITY, VFR_STOP_MUX_LOST };
typedef unsigned long long vfr_u64;

static struct {
    u32 active, start_ms, stop_ms;
    u32 frames, first_frame, failed, mux_written, audio_mode;
    u32 codec_fault, encoder_fault;
    u32 mux_context, preview_start, first_bundle, video_written;
    vfr_u64 storage_budget, storage_used;
    u32 prefix_ready, extra_samples, last_bundle_ms;
} vfr;
struct vfr_tables {
    u32 timestamps[VFR_MAX_FRAMES];
    _Alignas(64) u32 stts[2u*(VFR_MAX_FRAMES+1u)];
};
static struct vfr_tables *vfr_tables;
static u32 vfr_table_owner;
static int vfr_prepared,vfr_aac_trim_installed,vfr_aac_budget_installed;

static int vfr_active(void)
{
    return __atomic_load_n(&vfr.active,__ATOMIC_ACQUIRE)!=0;
}

static int vfr_input_closed(void)
{
    return __atomic_load_n(&vfr.stop_ms,__ATOMIC_ACQUIRE)!=0 || stopping();
}

static int vfr_slow_input(void)
{
    return vfr.preview_start || __atomic_load_n(&timing.slow_started,__ATOMIC_ACQUIRE);
}

__attribute__((used,noinline))
static void vfr_aac_packet_budget(u32 *limit,u32 units)
{
    CALL(0x104a4fb7u,void,u32 *)(limit);
    if (!vfr_active() || vfr.audio_mode!=2u || vfr_input_closed() ||
        !vfr_slow_input() ||
        !units || units>VFR_AAC_PACKET_UNITS) return;

    const u32 written=WORD(VFR_AUDIO_STATS+0xa8u), samples=units*VFR_AAC_UNIT_SAMPLES;
    /* The native writer just dequeued this packet. Its 0x60-byte size table
     * holds at most 24 access units. Let it write the complete live packet. */
    if (written<=VFR_MAX_MS*48u-samples && written+samples>*limit)
        *limit=written+samples;
}

__attribute__((naked))
static void vfr_aac_packet_budget_entry(void)
{
    /* 104A5064 loads the dequeued AAC unit count into r4. */
    __asm__ volatile("mov r1,r4\n b.w vfr_aac_packet_budget");
}

static u32 vfr_aac_trim_notice(u32 task,u32 event)
{
    /* Reaching the AAC budget during stop must not abort the video drain. */
    if (vfr_active() && vfr.audio_mode==2u && vfr_input_closed()) return 0;
    return CALL(0x103606e5u,u32,u32,u32)(task,event);
}

static void vfr_codec_task(u32 events)
{
    if (!vfr_active()) {
        CALL(VFR_CODEC_NATIVE,void,u32)(events);
        return;
    }
    if (events&0x200u) __atomic_store_n(&vfr.codec_fault,1u,__ATOMIC_RELEASE);
    if (events&0xffffu)
        CALL(((u32)vfr_codec_code+2u+VFR_CODEC_ENTRY)|1u,void,u32)(events&0xffffu);
    /* 104A1F58 collects completed pictures. Bound the wait between video
     * chunks without changing the native 12/15-sample buffer capacity.
     * The packer clears the count. Only its caller at 104A2754 stops the codec. */
    if ((events&0x40u) && vfr_slow_input() &&
        !__atomic_load_n(&vfr.codec_fault,__ATOMIC_ACQUIRE) && BYTE(CODEC_STATE)==2u && !vfr_input_closed()) {
        const u32 pending=WORD(VFR_PENDING_SAMPLES), retired=WORD(CODEC_RETIRED), now=tick();
        const int first=vfr.preview_start && !vfr.first_bundle && pending==retired;
        if (!pending) vfr.last_bundle_ms=now;
        else if (pending<HALF(0xb1d41c50u) &&
                 (first || now-vfr.last_bundle_ms>=VFR_BUNDLE_MS)) {
            if (first) {
                vfr.first_bundle=pending;
                TRACE(first_bundle,pending);
            }
            vfr.last_bundle_ms=now;
            CALL(((u32)vfr_codec_code+2u+0x104a27e4u-VFR_CODEC_BASE)|1u,void,void)();
        }
    }
    if (events&0xffff0000u) CALL(VFR_CODEC_NATIVE,void,u32)(events&0xffff0000u);
}

static void vfr_audio_task(u32 events)
{
    __atomic_fetch_or(&trace.mux_writer_events,events&0x1800u,__ATOMIC_RELAXED);
    const u32 stop=__atomic_load_n(&vfr.stop_ms,__ATOMIC_ACQUIRE);
    if (!vfr.audio_mode || !(events&0x120u) || (!stop && !vfr_slow_input())) {
        CALL(VFR_AUDIO_NATIVE,void,u32)(events);
        return;
    }

    /* The audio writer's time allowance is expressed in nominal video frames. */
    const u32 count=WORD(VFR_AUDIO_VIDEO_COUNT);
    const u32 now=stop ? stop : tick();
    const u32 elapsed=now-vfr.start_ms;
    const u32 budget=elapsed>VFR_MAX_MS ? 0u : clip_rate->setting==4u ?
        ((elapsed+200u)*30u+1000u)/1001u : clip_rate->setting==6u ?
        ((elapsed+200u)*24u+1000u)/1001u : (elapsed+239u)/40u;
    const u32 extra=budget>count ? budget-count : 0u;
    WORD(VFR_AUDIO_VIDEO_COUNT)=count+extra;
    /* A sparse video track can leave whole audio packets waiting between
     * video bundles. Use the stock audio writer after the first video write. */
    if (count && BYTE(VFR_AUDIO_STATE)==1u && WORD(VFR_AUDIO_STATS+0x90u)==1u &&
        !(WORD(VFR_AUDIO_STATS+0x98u)|WORD(VFR_AUDIO_STATS+0x9cu)) &&
        !CALL(0x10550d43u,u32,u32,u32)(VFR_VIDEO_PACKETS,0u) &&
        CALL(0x10550d43u,u32,u32,u32)(VFR_AUDIO_PACKETS,0u)) {
        CALL(0x104a500fu,void,void)();
    }
    CALL(VFR_AUDIO_NATIVE,void,u32)(events);
    const u32 after=WORD(VFR_AUDIO_VIDEO_COUNT);
    if (after>=count+extra) WORD(VFR_AUDIO_VIDEO_COUNT)=after-extra;
    if (after>count+extra) __atomic_store_n(&vfr.video_written,1u,__ATOMIC_RELEASE);
}

static void vfr_encoder_task(u32 events)
{
    if (events&0x1c00u) __atomic_store_n(&vfr.encoder_fault,1u,__ATOMIC_RELEASE);
    /* One graph event can queue the entire prefix. On completion, let
     * 10485320 latch the next start before 104860A2 clears the busy flag. */
    if ((events&0x100u) && __atomic_load_n(&vfr.extra_samples,__ATOMIC_ACQUIRE) &&
        BYTE(CODEC_STATE)==2u && WORD(VFR_VIDEO_SUBMITTED)>WORD(VFR_VIDEO_STARTED))
        events|=RECORDER_DRAIN;
    if (events&2u) {
        u32 expected=0;
        const u32 now=tick();
        __atomic_compare_exchange_n(&vfr.stop_ms,&expected,now,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
    }
    CALL(((u32)vfr_rec_code+VFR_REC_ENTRY)|1u,void,u32)(events);
}

static vfr_u64 vfr_read_size(u32 address)
{
    const u32 high=WORD(address+4u), low=WORD(address);
    /* A changing high word leaves the previous complete count in effect. */
    return high==WORD(address+4u) ? ((vfr_u64)high<<32)|low : 0;
}

static u32 vfr_storage_context(void)
{
    const u32 work=WORD(VFR_MUX_WORK), size=WORD(VFR_MUX_WORK+4u);
    return work && !(work&3u) && size>=VFR_MUX_WORK_OFFSET+0x710u && size<=~work ?
        work+VFR_MUX_WORK_OFFSET : 0;
}

static void vfr_use_storage_budget(void)
{
    const u32 limit=WORD(ENCODER_ARGS+0x5cu);
    TRACE(native_limit_ms,limit);
    const u32 slot=BYTE(VFR_VOLUME_CONFIG+0x88u), volumes=VFR_VOLUME_CONFIG+0x40u;
    if (!limit || limit>=VFR_LIMIT_MS || slot>1u || WORD(VFR_VOLUME_CONFIG)!=1u ||
        !WORD(volumes) || !WORD(ENCODER_ARGS+0x54u)) return;

    const u32 volume=volumes+32u*slot;
    const u32 files=WORD(VFR_VOLUME_CONFIG+0xccu), reserved_files=WORD(VFR_VOLUME_CONFIG+0x90u);
    const u32 available_files=WORD(volume+0x20u);
    if (BYTE(volume+8u)!=5u || !BYTE(volume+0x1cu) ||
        files>available_files || reserved_files>available_files-files) return;

    const u32 context=vfr_storage_context();
    if (!context || WORD(context+0x430u)!=3840u || WORD(context+0x434u)!=2160u ||
        !WORD(context+VFR_MUX_FILE_LIMIT+4u)) return;
    /* 1048FFAC copies the chosen volume's free bytes into the start packet.
     * Require the corresponding volume snapshot before using its reserve. */
    const vfr_u64 free=vfr_read_size(ENCODER_ARGS+0x48u);
    const vfr_u64 volume_free=vfr_read_size(volume+0x10u);
    const vfr_u64 reserve=(vfr_u64)WORD(VFR_VOLUME_CONFIG+0x94u)+VFR_CLOSE_RESERVE;
    const vfr_u64 used=vfr_read_size(context+VFR_MUX_POSITION);
    if (!volume_free || free!=volume_free || free<=reserve || used>=free-reserve ||
        BYTE(VFR_VOLUME_CONFIG+0x88u)!=slot) return;

    /* The writer is already open. Change only this encoder's ordinary
     * frame/time stop budget; the muxer keeps its own file size checks. */
    vfr.mux_context=context;
    vfr.storage_budget=free-reserve;
    vfr.storage_used=used;
    TRACE(storage_budget_mib,(u32)(vfr.storage_budget>>20));
    WORD(ENCODER_ARGS+0x5cu)=VFR_LIMIT_MS;
}

static void vfr_rec_clock(u32 *limit_reached)
{
    CALL(0x1048583fu,void,u32 *)(limit_reached);
    const u32 stop=__atomic_load_n(&vfr.stop_ms,__ATOMIC_ACQUIRE);
    const u32 elapsed=(stop ? stop : tick())-vfr.start_ms;
    const u32 limit=WORD(ENCODER_ARGS+0x5cu);
    WORD(RECORDED_MS)=elapsed;
    u32 reason=0;
    if (elapsed>=VFR_LIMIT_MS) reason=VFR_STOP_DURATION;
    else if (*limit_reached || (limit && elapsed>=limit)) reason=VFR_STOP_NATIVE;
    else if (!stop && vfr.mux_context) {
        if (vfr_storage_context()!=vfr.mux_context) reason=VFR_STOP_MUX_LOST;
        else {
            const vfr_u64 used=vfr_read_size(vfr.mux_context+VFR_MUX_POSITION);
            if (used>vfr.storage_used) vfr.storage_used=used;
            TRACE(storage_used_mib,(u32)(vfr.storage_used>>20));
            if (vfr.storage_used>=vfr.storage_budget) reason=VFR_STOP_CAPACITY;
        }
    }
    if (reason) {
        u32 pending=0;
        __atomic_compare_exchange_n(&trace.stop_condition,&pending,reason,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
        *limit_reached=1u;
    }
}

static u32 vfr_div(u32 value,u32 divisor)
{
    u32 quotient;
    __asm__(".arch_extension idiv\n\tudiv %0,%1,%2" : "=r"(quotient) : "r"(value),"r"(divisor));
    return quotient;
}

static u32 vfr_be32(u32 address)
{
    return CALL(0x10620d7du,u32,u32)(address);
}

static u32 vfr_audio_samples(u32 context,u32 bytes)
{
    const u32 entries=vfr_be32(context+0x3acu), table=WORD(context+0x3b0u);
    /* PCM stts entries count 48 kHz samples. AAC-LC entries count
     * access units, each representing 1024 samples at the same rate. */
    const u32 delta=vfr.audio_mode==2u ? VFR_AAC_UNIT_SAMPLES : 1u;
    const u32 limit=(VFR_MAX_MS*48u)/delta;
    u32 count=WORD(context+0x494u);
    if (entries>64u || (entries && (table<context || table-context>bytes-8u*entries)) ||
        (count && WORD(context+0x48cu)!=delta) || count>limit) return 0;
    for (u32 i=0;i<entries;++i) {
        const u32 run=vfr_be32(table+8u*i);
        if (vfr_be32(table+8u*i+4u)!=delta || run>limit-count) return 0;
        count+=run;
    }
    return count*delta;
}

u32 z72_slow_shutter_mux(u32 context,u32 flags,u32 (*finish)(u32,u32))
{
    if (!vfr_active()) return finish(context,flags);
    TRACE(mux_status,MUX_CONTEXT);
    /* The recorder gives the muxer the type-4 work buffer after its 2 KiB
     * prefix. The context and its sample tables share that allocation. */
    const u32 work=WORD(VFR_MUX_WORK), work_size=WORD(VFR_MUX_WORK+4u);
    if (!work || context-work!=VFR_MUX_WORK_OFFSET || (context&3u) ||
        work_size<VFR_MUX_WORK_OFFSET+0x710u || work_size>~work)
        return finish(context,flags);
    const u32 scale=WORD(context+0x43cu)>>(BYTE(context+0x443u)==1u);
    const u32 nominal_delta=WORD(context+0x448u);
    TRACE(mux_status,MUX_FORMAT);
    if (WORD(context+0x430u)!=3840u || WORD(context+0x434u)!=2160u ||
        scale!=clip_rate->numerator || nominal_delta!=clip_rate->denominator)
        return finish(context,flags);

    const u32 samples=WORD(context+0x464u);
    const u32 recorded=__atomic_load_n(&vfr.frames,__ATOMIC_ACQUIRE);
    const u32 first=vfr.first_frame;
    const u32 stop=__atomic_load_n(&vfr.stop_ms,__ATOMIC_ACQUIRE);
    const u32 codec_fault=__atomic_load_n(&vfr.codec_fault,__ATOMIC_ACQUIRE);
    const u32 encoder_fault=__atomic_load_n(&vfr.encoder_fault,__ATOMIC_ACQUIRE);
    const int clean_stop=stop && !codec_fault && !encoder_fault;
    const u32 failed=vfr.failed;
    const int reordered=vfr_be32(context+0x268u)>1u;
    TRACE(mux_submitted,recorded);
    TRACE(mux_samples,samples);
    TRACE(mux_first_frame,first);
    TRACE(mux_sample_flags,!!stop | (!!codec_fault<<1) | (!!encoder_fault<<2) |
          (!!failed<<3) | (reordered<<4));
    TRACE(mux_elapsed_ms,stop ? stop-vfr.start_ms : 0u);
    TRACE(mux_status,MUX_SAMPLES);
    if (!samples || samples>recorded || recorded>VFR_MAX_FRAMES || first>=samples || failed ||
        reordered || (samples<recorded && !clean_stop)) {
        return finish(context,flags);
    }

    /* Hold the last written picture over the measured time of any input
     * samples the recorder dropped at close. */
    const u32 unwritten_ms=vfr_tables->timestamps[recorded-1u]-vfr_tables->timestamps[samples-1u];
    if (unwritten_ms>VFR_MAX_INTERVAL_MS*(recorded-samples)) {
        TRACE(mux_status,MUX_UNWRITTEN_TIME);
        TRACE(mux_interval_ms,unwritten_ms);
        return finish(context,flags);
    }

    const u32 audio=vfr.audio_mode ? vfr_audio_samples(context,work_size-VFR_MUX_WORK_OFFSET) : 0u;
    /* Match the native movie header's conversion from the 48 kHz track. */
    const u32 ticks_per_ms=scale/1000u;
    const u32 elapsed=stop-vfr.start_ms;
    const u32 clock_total=stop && elapsed<=VFR_MAX_MS ? elapsed*ticks_per_ms : 0u;
    const u32 total=vfr.audio_mode ? audio/48u*ticks_per_ms+audio%48u*ticks_per_ms/48u :
        clock_total;
    TRACE(mux_audio_samples,audio);
    if (total<samples) {
        TRACE(mux_status,MUX_AUDIO);
        return finish(context,flags);
    }

    /* On a clean stop, a small clock difference accumulated over a long
     * clip can make the audio endpoint exceed the last-frame hold limit.
     * For drift within 0.2% and the existing closing allowance, check the
     * final hold against the capture clock and spread the correction over
     * the video track. */
    const u32 lead=total>clock_total ? total-clock_total : 0u;
    const u32 timeline_total=clean_stop && lead>VFR_MAX_INTERVAL_MS*ticks_per_ms &&
        lead<=(VFR_MAX_MS-VFR_LIMIT_MS)*ticks_per_ms && lead<=clock_total/500u ?
        clock_total : total;
    /* Keep the whole audio track. Recover the initial delivery latency
     * gradually over at most 32 real intervals, then follow the input clock.
     * Only the first exposure can have extra encoded samples. */
    const u32 extra=__atomic_load_n(&vfr.extra_samples,__ATOMIC_ACQUIRE);
    const u32 prefix=extra<samples ? extra+1u : samples;
    u32 head_ticks=0,head_intervals=0;
    if (clean_stop && vfr.preview_start && !first && samples>1u) {
        const u32 delay=vfr_tables->timestamps[0]-vfr.start_ms;
        const u32 span=vfr_tables->timestamps[recorded-1u]-vfr_tables->timestamps[0];
        if (delay<=6000u && span<=VFR_MAX_MS && timeline_total>span*ticks_per_ms) {
            head_intervals=samples-prefix;
            if (head_intervals>VFR_HEAD_INTERVALS) head_intervals=VFR_HEAD_INTERVALS;
            const u32 available=timeline_total-span*ticks_per_ms;
            if (head_intervals && available>nominal_delta) {
                head_ticks=delay*ticks_per_ms;
                if (head_ticks>available-nominal_delta) head_ticks=available-nominal_delta;
                TRACE(start_spread_ms,vfr_div(head_ticks,ticks_per_ms));
            }
        }
    }
    u32 end=0,group_ticks=0;
    u32 ticks=0, clock_ticks=0, runs=0, run_count=0, run_delta=0;
    for (u32 i=0;i<samples;++i) {
        if (i==end) {
            end=i ? i+1u : prefix;
            group_ticks=nominal_delta;
            if (end==samples) {
                group_ticks=timeline_total-clock_ticks;
                if (group_ticks<end-i || group_ticks>(VFR_MAX_INTERVAL_MS+unwritten_ms)*ticks_per_ms) {
                    TRACE(mux_status,MUX_TAIL);
                    TRACE(mux_video_ticks,clock_ticks);
                    TRACE(mux_interval_ms,unwritten_ms);
                    return finish(context,flags);
                }
            } else if (i>=first) {
                const u32 interval=vfr_tables->timestamps[end]-vfr_tables->timestamps[i];
                if (interval>VFR_MAX_INTERVAL_MS) {
                    TRACE(mux_status,MUX_FRAME_INTERVAL);
                    TRACE(mux_frame,i);
                    TRACE(mux_interval_ms,interval);
                    return finish(context,flags);
                }
                if (interval>2u*clip_rate->period_us/1000u) group_ticks=ticks_per_ms*interval;
                if (head_intervals) {
                    const u32 share=vfr_div(head_ticks,head_intervals--);
                    group_ticks+=share;
                    head_ticks-=share;
                }
            }
            if (clean_stop && end<samples) {
                const u32 available=timeline_total-clock_ticks-(samples-end);
                if (group_ticks>available) group_ticks=available;
            }
        }
        u32 delta=vfr_div(group_ticks,end-i);
        group_ticks-=delta;
        clock_ticks+=delta;
        if (timeline_total!=total || prefix>1u) {
            u32 endpoint=timeline_total==total ? clock_ticks : (u32)CALL(0x10436e40u,vfr_u64,vfr_u64,vfr_u64)(
                (vfr_u64)clock_ticks*total,timeline_total);
            /* Keep the presentation grid close to the native AVC rate.
             * With 500-tick steps FFmpeg 4.3 selects the slower AVC time
             * base for output and collapses adjacent startup timestamps. */
            if (prefix>1u && i+1u<samples) {
                const u32 step=VFR_PRESENTATION_STEP;
                const u32 latest=total-(samples-i-1u);
                endpoint=(endpoint+step/2u)/step*step;
                if (endpoint<=ticks) endpoint=ticks+step;
                if (endpoint>latest) endpoint=latest;
            }
            delta=endpoint-ticks;
        }
        if (run_count && delta!=run_delta) {
            vfr_tables->stts[2u*runs]=__builtin_bswap32(run_count);
            vfr_tables->stts[2u*runs+1u]=__builtin_bswap32(run_delta);
            ++runs;
            run_count=0;
        }
        run_delta=delta;
        ++run_count;
        ticks+=delta;
    }

    /* The native finalizer appends the last run and rebuilds all durations. */
    const u32 table=WORD(context+0x204u), old_runs=WORD(context+0x200u);
    const u32 old_count=WORD(context+0x46cu), old_delta=WORD(context+0x470u);
    WORD(context+0x204u)=(u32)vfr_tables->stts;
    WORD(context+0x200u)=__builtin_bswap32(runs);
    WORD(context+0x46cu)=run_count;
    WORD(context+0x470u)=run_delta;
    const u32 result=finish(context,flags);
    WORD(context+0x204u)=table;
    WORD(context+0x200u)=old_runs;
    WORD(context+0x46cu)=old_count;
    WORD(context+0x470u)=old_delta;
    __atomic_store_n(&vfr.mux_written,!result,__ATOMIC_RELEASE);
    TRACE(mux_video_ticks,ticks);
    TRACE(mux_status,result ? MUX_NATIVE_FAILED : MUX_WRITTEN);
    return result;
}

static int vfr_owns_hooks(void)
{
    return WORD(VFR_CODEC_SLOT)==(u32)vfr_codec_task && z72_movie_record_owned() && z72_movie_mux_owned();
}

static int vfr_prepare(u32 audio_mode)
{
    if (WORD(VFR_CODEC_SLOT)!=VFR_CODEC_NATIVE || !z72_movie_record_owned() || !z72_movie_mux_owned())
        return 0;
    if (audio_mode==2u && !vfr_aac_trim_installed) {
        static const struct z72_inline_site site={
            .site=0x104a5128u,.original=0xfadcf6bbu,.continuation=0x9030f8c8u,.island=0x100fffb0u
        };
        if (z72_inline_call_install(&site,(u32)vfr_aac_trim_notice)!=Z72_INLINE_READY) return 0;
        vfr_aac_trim_installed=1;
    }
    if (audio_mode==2u && !vfr_aac_budget_installed) {
        static const struct z72_inline_site site={
            .site=0x104a506au,.original=0xffa4f7ffu,.continuation=0xf8d5981cu,.island=0x100fff60u
        };
        if (z72_inline_call_install(&site,(u32)vfr_aac_packet_budget_entry)!=Z72_INLINE_READY) return 0;
        vfr_aac_budget_installed=1;
    }
    if (!vfr_prepared) {
        if (!vfr_build_dispatch((u32)vfr_rec_clock)) return 0;
        vfr_prepared=1;
    }
    return z72_movie_hook_replace(VFR_CODEC_SLOT,VFR_CODEC_NATIVE,(u32)vfr_codec_task);
}

static void vfr_release_tables(void)
{
    z72_movie_hook_replace(VFR_CODEC_SLOT,(u32)vfr_codec_task,VFR_CODEC_NATIVE);
    if (vfr_table_owner) CALL(0x1034fe7fu,void,u32)(vfr_table_owner);
    vfr_table_owner=0;
    vfr_tables=0;
}

static int vfr_arm(u32 audio_mode)
{
    if (BYTE(CODEC_STATE) || vfr_table_owner || !vfr_prepare(audio_mode)) return 0;
    const u32 owner=CALL(0x1034fe31u,u32,u32,u32)(sizeof(*vfr_tables)+63u,0u);
    if (!owner) {
        vfr_release_tables();
        return 0;
    }
    vfr_table_owner=owner;
    vfr_tables=(struct vfr_tables *)((owner+63u)&~63u);
    CALL(0x10361035u,void,void *,u32)(&output,sizeof(output));
    CALL(0x10361035u,void,void *,u32)(&vfr,sizeof(vfr));
    if (!install_graph()) {
        vfr_release_tables();
        return 0;
    }
    vfr.audio_mode=audio_mode;
    __atomic_store_n(&timing.slow_started,0u,__ATOMIC_RELEASE);
    /* The native graph can leave preview before MOVS_RF receives REC.
     * Use the validated setting for this clip, independent of the old graph. */
    vfr.preview_start=clip_tv!=NO_SLOW_TV;
    TRACE(preview_start,vfr.preview_start);
    vfr.start_ms=tick();
    vfr_use_storage_budget();
    __atomic_store_n(&vfr.active,1u,__ATOMIC_RELEASE);
    __atomic_store_n(&output.enabled,1u,__ATOMIC_RELEASE);
    if (vfr.preview_start && BYTE(CAPTURE_TYPE)==clip_rate->format->raw_type &&
        !sensor_shutter_matches(clip_rate,clip_tv) && !post_timing(clip_rate))
        __atomic_add_fetch(&trace.startup_posts,1u,__ATOMIC_RELAXED);
    return 1;
}

static int vfr_submit(const u32 *request,u32 entries,u32 now)
{
    /* A threaded decoder needs several pictures before its first output.
     * Copy one exposure once and keep that copy immutable until drain. */
    u32 pixels=0;
    if (!vfr.frames && __atomic_load_n(&vfr.prefix_ready,__ATOMIC_ACQUIRE) &&
        sensor_shutter_matches(clip_rate,clip_tv) && !vfr_input_closed()) {
        pixels=repeat_buffer[0].pixels;
        CALL(0x10360f44u,void,void *,const void *,u32)((void *)pixels,
            (const void *)WORD(request[0]+20u),uhd.slot_bytes);
        __asm__ volatile("dmb sy" ::: "memory");
        if (tick()-now>uhd.copy_ms) pixels=0;
    }
    if (!CALL(0x10360f19u,int,u32)(VIDEO_MUTEX)) {
        if (!vfr_input_closed()) vfr.failed=1;
        return 0;
    }
    int result=0;
    const u32 ordinal=WORD(VFR_VIDEO_SUBMITTED)+CALL(0x10550d43u,u32,u32,u32)(VIDEO_QUEUE,0u);
    if (!vfr_input_closed() && ordinal<VFR_MAX_FRAMES && (!vfr.frames || vfr.frames==ordinal) && recording() &&
        queue_matches(entries) && room_for_frames(1u)) {
        u32 copy[8];
        for (u32 i=0;i<7u;++i) copy[i]=WORD(request[0]+4u*i);
        copy[7]=0;
        if (CALL(0x10550bb3u,u32,u32,u32,const u32 *)(VIDEO_QUEUE,0u,copy)) {
            if (!vfr.frames) {
                vfr.first_frame=ordinal;
                TRACE(first_input_ms,now-vfr.start_ms);
                TRACE(first_period_us,measured_period());
            }
            u32 count=ordinal+1u;
            vfr_tables->timestamps[ordinal]=now;
            /* Short exposures need fewer repeats to prime the decoder.
             * Keep the entire group inside one exposure's display time. */
            const u32 copies=clip_tv==TV_4 ? 12u : clip_tv==TV_3 ? 14u : 16u;
            if (pixels && !ordinal && room_for_frames(copies-1u)) {
                copy[5]=pixels;
                copy[6]=pixels+uhd.uv_offset;
                while (count<copies && !vfr_input_closed() &&
                       CALL(0x10550bb3u,u32,u32,u32,const u32 *)(VIDEO_QUEUE,0u,copy)) {
                    vfr_tables->timestamps[count++]=now;
                }
                if (count>1u) {
                    __atomic_store_n(&vfr.extra_samples,count-1u,__ATOMIC_RELEASE);
                    TRACE(start_repeats,count-1u);
                    __atomic_store_n(&output.repeated,1u,__ATOMIC_RELEASE);
                    WORD(VIDEO_REPEATED)=1u;
                }
            }
            __atomic_store_n(&vfr.frames,count,__ATOMIC_RELEASE);
            result=1;
        }
    }
    CALL(0x10360f13u,void,u32)(VIDEO_MUTEX);
    if (!result && !vfr_input_closed()) vfr.failed=1;
    return result;
}

#endif
