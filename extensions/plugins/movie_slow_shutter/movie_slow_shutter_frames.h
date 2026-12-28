/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_SLOW_SHUTTER_FRAMES_H
#define Z72_MOVIE_SLOW_SHUTTER_FRAMES_H

#include "movie_frame_buffer.h"

enum {
    GRAPH_SLOT=0xb2bd0fa4u, GRAPH_NATIVE=0x10269f0du, GRAPH_CODE=0x64u,
    NATIVE_UPLOAD=0x10484bf5u, VIDEO_QUEUE=0xb1f58e04u, VIDEO_MUTEX=0xb1811778u,
    RECORDER_EVENTS=0xb1f58dd8u, RECORDER_DRAIN=0x10u,
    CODEC_STATE=0xb1808d48u, CODEC_DRIVER=CODEC_STATE+0x34u, CODEC_NOTICE=0x104a22f5u,
    CODEC_INPUT=CODEC_STATE+0x40u, CODEC_LANE_EVENT=0xb1d41f08u,
    CODEC_INPUT_MODE=0xb1d41c5cu, CODEC_LAST_Y=0xb1d41ca0u,
    CODEC_RING_WRITE=0xb1d41f00u, CODEC_RING_READ=0xb1d41f04u, CODEC_RING_SLOTS=30u,
    VIDEO_REPEATED=0xb1811784u, QUEUE_SLOTS=60u, REPEAT_QUEUE_LIMIT=50u,
    WORK_BUFFERS=9u, MAX_REPEATS=25u
};
static u32 repeat_count;
static int graph_prepared;
static _Alignas(64) unsigned char graph_dispatch[GRAPH_CODE+24u];
static struct {
    struct z72_buffer storage;
    u32 pixels, inputs_pending;
    u32 lease_count, leases[MAX_REPEATS];
} repeat_buffer[WORK_BUFFERS];
static struct {
    u32 enabled, active, graph_frames, last_frame_ms, repeated, failed;
    u32 entries, credit_us, codec_slot;
    int live_credit_us;
} output;

static int video_ram(u32 address,u32 bytes)
{
    return !(address&3u) && address>=0xb1800000u && address<=0xb8000000u-bytes;
}

static int codec_accepts_input(void)
{
    const u32 state=BYTE(CODEC_STATE), mode=BYTE(CODEC_INPUT_MODE);
    return state==codec_state && mode==codec_input_mode &&
        ((state==2u && !mode) || (state==4u && mode==1u));
}

static u32 codec_handler_slot(void)
{
    const u32 driver=WORD(CODEC_DRIVER);
    return video_ram(driver,0x44u) ? driver+4u : 0u;
}

static int codec_batch(u32 batch)
{
    return video_ram(batch,0x52u) && WORD(batch)==3u && HALF(batch+0x50u)==clip_rate->format->stride;
}

static int batch_has_pixels(u32 batch,u32 pixels)
{
    if (!batch) return 0;
    if (!codec_batch(batch)) return 1;
    for (u32 i=0;i<3u;++i)
        if (WORD(batch+8u+12u*i)==pixels) return 1;
    return 0;
}

static u32 codec_notice(u32 device,u32 notice)
{
    if (__atomic_load_n(&output.enabled,__ATOMIC_ACQUIRE) && codec_accepts_input() && video_ram(notice&~3u,4u)) {
        const u32 type=BYTE(notice);
        if ((type==2u || type==3u) && !BYTE(CODEC_LANE_EVENT)) {
            const u32 lane=type-2u;
            const u32 batch=WORD(CODEC_INPUT+4u*lane);
            const struct movie_format *format=clip_rate->format;
            const int count_all=format==&uhd && !codec_input_mode;
            if (codec_batch(batch) && (!count_all || WORD(CODEC_LANE_EVENT+4u+4u*lane)==1u)) {
                /* In mode 1 the next batch can reuse the last source on underrun.
                 * An earlier source followed by a different address has left that cache. */
                const u32 fallback=codec_input_mode ? WORD(batch+32u) : 0u;
                for (u32 i=0;i<repeat_count;++i) {
                    u32 remaining=__atomic_load_n(&repeat_buffer[i].inputs_pending,__ATOMIC_ACQUIRE);
                    if (!remaining) continue;
                    /* The native codec ring adds the horizontal crop to both planes. */
                    const u32 cropped=repeat_buffer[i].pixels+format->crop_x;
                    if (cropped==fallback) continue;
                    u32 matches=0;
                    for (u32 frame=0;frame<3u;++frame) {
                        const u32 yuv=batch+8u+12u*frame;
                        if (WORD(yuv)==cropped && WORD(yuv+4u)==cropped+format->uv_offset) ++matches;
                    }
                    if (!matches) continue;
                    const u32 consumed=count_all ? matches : 1u;
                    if (consumed<=remaining) __atomic_compare_exchange_n(&repeat_buffer[i].inputs_pending,
                        &remaining,remaining-consumed,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
                }
            }
        }
    }
    return CALL(CODEC_NOTICE,u32,u32,u32)(device,notice);
}

static int install_codec(void)
{
    const u32 slot=codec_handler_slot();
    if (!slot || !codec_accepts_input() || !z72_movie_hook_replace(slot,CODEC_NOTICE,(u32)codec_notice)) return 0;
    output.codec_slot=slot;
    return 1;
}

static int owns_codec(void)
{
    const u32 slot=codec_handler_slot();
    return slot && slot==output.codec_slot && WORD(slot)==(u32)codec_notice;
}

static void uninstall_codec(void)
{
    const u32 slot=codec_handler_slot();
    if (!slot || slot!=output.codec_slot) return;
    z72_movie_hook_replace(slot,(u32)codec_notice,CODEC_NOTICE);
}

static int codec_has_pixels(u32 pixels)
{
    const u32 cropped=pixels+clip_rate->format->crop_x;
    /* Only mode 1 can refill a group from the cached address when the ring has
     * fewer than three entries. Preserve the old guard outside UHD mode 0. */
    const int may_replay=clip_rate->format==&hd || !codec_accepts_input() || BYTE(CODEC_INPUT_MODE);
    return (may_replay && WORD(CODEC_LAST_Y)==cropped) ||
        batch_has_pixels(WORD(CODEC_INPUT),cropped) || batch_has_pixels(WORD(CODEC_INPUT+4u),cropped);
}

static int codec_released(u32 buffer)
{
    if (__atomic_load_n(&repeat_buffer[buffer].inputs_pending,__ATOMIC_ACQUIRE) ||
        !codec_accepts_input() || !owns_codec()) return 0;
    return !codec_has_pixels(repeat_buffer[buffer].pixels);
}

static int allocate_repeats(void)
{
    const struct movie_format *format=clip_rate->format;
    while (repeat_count<format->max_buffers) {
        struct z72_buffer *storage=&repeat_buffer[repeat_count].storage;
        if (!z72_movie_frame_acquire(storage,format->slot_bytes,0)) break;
        repeat_buffer[repeat_count].inputs_pending=0;
        repeat_buffer[repeat_count].lease_count=0;
        repeat_buffer[repeat_count++].pixels=(u32)storage->data;
    }
    TRACE(buffers_allocated,repeat_count);
    if (repeat_count>=format->min_buffers) return 1;
    while (repeat_count) z72_buffer_release(&repeat_buffer[--repeat_count].storage);
    return 0;
}

/* The CPU copies into cacheable private RAM. Publish the entire aligned
 * frame before handing a descriptor to the encoder. */
static void copy_repeat(u32 index,u32 source,u32 bytes)
{
    const u32 dest=repeat_buffer[index].pixels;
    CALL(0x10360f44u,void,void *,const void *,u32)((void *)dest,(const void *)source,bytes);
    if (repeat_buffer[index].storage.source==Z72_BUFFER_LOCAL)
        CALL(0x1034f9edu,void,u32,u32)(dest,bytes);
    __asm__ volatile("dmb sy" ::: "memory");
}

static int stock_yuv(u32 desc)
{
    const struct movie_format *format=clip_rate->format;
    if (!video_ram(desc,28u) || HALF(desc)!=2u || HALF(desc+2u)!=format->stride ||
        HALF(desc+4u)!=format->stride || HALF(desc+6u)!=format->stride || HALF(desc+8u)!=format->rows ||
        HALF(desc+10u)!=format->width || HALF(desc+12u)!=format->height || HALF(desc+14u)!=format->crop_x ||
        HALF(desc+16u)) return 0;
    const u32 y=WORD(desc+20u), uv=WORD(desc+24u);
    return !(y&511u) && y>=0x50700000u && y<=0xffffffffu-format->slot_bytes &&
           uv==y+format->uv_offset && z72_raw_identity_span(y,format->slot_bytes);
}

static int repeat_retained(u32 entries,u32 buffer)
{
    /* Submission moves each reference to list 1. Only retirement clears it. */
    for (u32 i=0;i<repeat_buffer[buffer].lease_count;++i) {
        const u32 entry=entries+8u*repeat_buffer[buffer].leases[i], descriptor=WORD(entry+4u);
        if (WORD(entry) && (!video_ram(descriptor,32u) ||
            WORD(descriptor+0x14u)==repeat_buffer[buffer].pixels)) return 1;
    }
    return 0;
}

static int release_repeats(void)
{
    const u32 entries=WORD(VIDEO_QUEUE+0x10u);
    if (output.repeated) {
        if (entries!=output.entries || !video_ram(entries,8u*QUEUE_SLOTS)) return 0;
        /* An input buffer can appear in several entries awaiting output retirement. */
        for (u32 slot=0;slot<QUEUE_SLOTS;++slot) {
            const u32 entry=entries+8u*slot;
            if (!WORD(entry)) continue;
            const u32 descriptor=WORD(entry+4u);
            if (!video_ram(descriptor,32u)) return 0;
            const u32 pixels=WORD(descriptor+20u);
            for (u32 i=0;i<repeat_count;++i)
                if (pixels==repeat_buffer[i].pixels) return 0;
        }
    }
    while (repeat_count) z72_buffer_release(&repeat_buffer[--repeat_count].storage);
    return 1;
}

static int queue_matches(u32 entries)
{
    return WORD(VIDEO_QUEUE)==2u && WORD(VIDEO_QUEUE+4u)==QUEUE_SLOTS &&
        WORD(VIDEO_QUEUE+8u)==32u && video_ram(WORD(VIDEO_QUEUE+0x0cu),64u) && video_ram(entries,8u*QUEUE_SLOTS) &&
        WORD(VIDEO_QUEUE+0x10u)==entries;
}

static int room_for_frames(u32 frames)
{
    const u32 waiting=CALL(0x10550d43u,u32,u32,u32)(VIDEO_QUEUE,0u);
    const u32 inflight=CALL(0x10550d43u,u32,u32,u32)(VIDEO_QUEUE,1u);
    if (waiting+inflight+frames>=REPEAT_QUEUE_LIMIT) return 0;
    if (clip_rate->format==&hd && !live_shutter(clip_rate) && clip_tv>=TV_2) return 1;

    /* The recorder submits all waiting descriptors under VIDEO_MUTEX.
     * The codec's input ring reserves one entry to distinguish full from empty. */
    const u32 write=WORD(CODEC_RING_WRITE), read=WORD(CODEC_RING_READ);
    if (write>=CODEC_RING_SLOTS || read>=CODEC_RING_SLOTS) return 0;
    const u32 queued=write>=read ? write-read : write+CODEC_RING_SLOTS-read;
    return queued+waiting+frames<CODEC_RING_SLOTS;
}

static u32 submit_frames(u32 desc,u32 entries,u32 repeats,u32 period)
{
    const struct movie_format *format=clip_rate->format;
    const int shared=live_shutter(clip_rate) || clip_tv<TV_15;
    const int count_all=format==&uhd && !codec_input_mode;
    const u32 frame_ms=(clip_rate->period_us+999u)/1000u;
    const u32 reserve=format->copy_ms+frame_ms;
    u32 wait_ms=count_all && period/1000u>reserve ? period/1000u-reserve : 0u;
    if (wait_ms>3u*frame_ms) wait_ms=3u*frame_ms;
    const u32 wait_start=tick();
    u32 buffer=WORK_BUFFERS;
    int valid_queue=0;
    for (;;) {
        if (!CALL(0x10360f19u,int,u32)(VIDEO_QUEUE+0x20u)) {
            valid_queue=0;
            break;
        }
        valid_queue=queue_matches(entries);
        if (valid_queue) {
            for (u32 i=0;i<repeat_count;++i) {
                const int pending=repeat_retained(entries,i);
                /* UHD counts every submitted use. HD shared copies still wait for
                 * the native output leases, since they only count the first ack. */
                const int busy=shared ? (repeat_buffer[i].lease_count && codec_has_pixels(repeat_buffer[i].pixels)) ||
                    (pending && (!count_all || !codec_released(i))) : pending && !codec_released(i);
                if (!busy) {
                    buffer=i;
                    break;
                }
            }
        }
        CALL(0x10360f13u,void,u32)(VIDEO_QUEUE+0x20u);
        const u32 elapsed=tick()-wait_start;
        if (buffer!=WORK_BUFFERS || !valid_queue || elapsed>=wait_ms || !recording() || WORD(PENDING_STOP) ||
            __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)!=APPLY || !codec_accepts_input() || !owns_codec()) break;
        /* The graph retains this source until return. Let the recorder and
         * codec run without either queue lock, leaving time for the copy. */
        const u32 left=wait_ms-elapsed;
        sleep_ms(left<10u ? left : 10u);
        if (tick()-wait_start>wait_ms || !recording() || WORD(PENDING_STOP)) break;
    }
    if (powering_off() || buffer==WORK_BUFFERS ||
        (count_all && (!recording() || WORD(PENDING_STOP) ||
         __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)!=APPLY))) return 0;

    /* The graph still owns this source and has yet to publish it to the encoder. */
    u32 copy[8];
    for (u32 i=0;i<7u;++i) copy[i]=WORD(desc+4u*i);
    copy[7]=0;
    const u32 dst=repeat_buffer[buffer].pixels, start=tick();
    copy_repeat(buffer,copy[5],format->slot_bytes);
    if (tick()-start>format->copy_ms) return 0;

    /* Use the same lock order as 10486376. The bulk copy runs outside both locks. */
    if (powering_off() || !recording() || !CALL(0x10360f19u,int,u32)(VIDEO_MUTEX)) return 0;
    u32 submitted=0;
    if (!powering_off() && recording() && __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)==APPLY &&
        queue_matches(entries) && room_for_frames(1u+repeats) &&
        CALL(0x10550bb3u,u32,u32,u32,const u32 *)(VIDEO_QUEUE,0u,copy)) {
        submitted=1;
        copy[5]=dst;
        copy[6]=dst+format->uv_offset;
        for (u32 i=0;i<repeats;++i) {
            if (!CALL(0x10550bb3u,u32,u32,u32,const u32 *)(VIDEO_QUEUE,0u,copy)) break;
            repeat_buffer[buffer].leases[i]=WORD(VIDEO_QUEUE+0x1cu);
            ++submitted;
        }
        if (submitted>1u) {
            repeat_buffer[buffer].lease_count=submitted-1u;
            /* The native recorder drains list 0 only after VIDEO_MUTEX is released. */
            __atomic_store_n(&repeat_buffer[buffer].inputs_pending,count_all ? submitted-1u : 1u,__ATOMIC_RELEASE);
            WORD(VIDEO_REPEATED)=1u;
        }
    }
    CALL(0x10360f13u,void,u32)(VIDEO_MUTEX);
    return submitted;
}

static int vfr_submit(const u32 *request,u32 entries,u32 now);
static int vfr_input_closed(void);

static u32 live_repeats(u32 elapsed,u32 period)
{
    if (elapsed>1250u) {
        __atomic_store_n(&output.failed,1u,__ATOMIC_RELEASE);
        return 0;
    }
    /* Account for the interval that actually elapsed. Sensor timing can update
     * before the last frame captured at the old speed reaches this callback. */
    output.live_credit_us+=(int)(elapsed*1000u)-(int)period;
    const int available=output.live_credit_us+(int)period/2;
    if (available<=0) return 0;
    u32 repeats=0;
    while (repeats<MAX_REPEATS && (u32)available>=(repeats+1u)*period) ++repeats;
    return repeats;
}

static void graph_upload(const u32 *request)
{
    const int variable=vfr_active();
    if (variable && vfr_input_closed()) return;
    if (!variable && stopping() && (!codec_accepts_input() || !owns_codec())) {
        CALL(NATIVE_UPLOAD,void,const u32 *)(request);
        return;
    }
    const int follow=live_shutter(clip_rate) && !variable;
    const u32 cached=WORD(SENSOR_PERIOD);
    const u32 period=!follow && !variable && slow_period(clip_tv,cached) ? cached : measured_period();
    const u32 output_period=clip_rate->period_us;
    const int apply=!powering_off() && __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)==APPLY;
    const int slow=apply && (follow || variable ? period>output_period+50u :
        HALF(SENSOR+0x0cu)==TV_UNIT && WORD(SENSOR+0x10u)==clip_tv*8u && slow_period(clip_tv,period));
    const u32 now=tick();
    const u32 last=__atomic_load_n(&output.last_frame_ms,__ATOMIC_ACQUIRE);
    u32 due=0;
    /* A timing update can precede the last stock-cadence frames already in flight.
     * Wait for a long source gap before submitting a full burst at the longest speeds. */
    if (!follow && !variable && slow && ((clip_rate->format==&hd && clip_tv>=TV_2) || now-last>=period/2000u)) {
        const u32 limit=clip_tv>=TV_15 ? 1u : clip_tv>=TV_8 ? 3u : clip_tv>=TV_4 ? 6u :
            clip_tv>=TV_2_5 ? 10u : clip_tv==TV_2 ? 12u : clip_tv==TV_1 ? MAX_REPEATS : 20u;
        output.credit_us+=period-output_period;
        while (due<limit && output.credit_us>=(due+1u)*output_period) ++due;
    } else output.credit_us=output_period/2u;

    const u32 entries=WORD(VIDEO_QUEUE+0x10u);
    u32 submitted=0;
    int valid_input=0;
    if (request[1]==1u && !request[2] && stock_yuv(request[0]) && queue_matches(entries)) {
        if (!output.entries) output.entries=entries;
        if (entries!=output.entries) {
            __atomic_store_n(&output.failed,1u,__ATOMIC_RELEASE);
        }
        else {
            if (follow && apply && __atomic_load_n(&output.graph_frames,__ATOMIC_ACQUIRE))
                due=live_repeats(now-last,output_period);
            __atomic_store_n(&output.last_frame_ms,now,__ATOMIC_RELEASE);
            valid_input=1;
            if (variable) {
                submitted=vfr_submit(request,entries,now);
                if (!submitted && !vfr_input_closed()) __atomic_store_n(&output.failed,1u,__ATOMIC_RELEASE);
            }
            else if (due) submitted=submit_frames(request[0],entries,due,period);
        }
    }
    if (!submitted) {
        if (variable && vfr_input_closed()) return;
        CALL(NATIVE_UPLOAD,void,const u32 *)(request);
    }
    if (valid_input) __atomic_add_fetch(&output.graph_frames,1u,__ATOMIC_RELEASE);
    /* Wake the native recorder after publishing input. Its event task owns codec submission. */
    if ((slow || due || (variable && submitted)) && recording() && (int)WORD(RECORDER_EVENTS+0x20u)>0)
        CALL(0x103606e5u,u32,u32,u32)(RECORDER_EVENTS,RECORDER_DRAIN);
    if (!due) return;
    const u32 repeated=submitted ? submitted-1u : 0u;
    if (follow) output.live_credit_us-=(int)(repeated*output_period);
    else output.credit_us-=repeated*output_period;
    if (repeated) __atomic_store_n(&output.repeated,1u,__ATOMIC_RELEASE);
    if (powering_off() || ((follow || clip_rate->format==&uhd) && (!recording() || stopping()))) return;
    if (follow ? output.live_credit_us>=(int)(2u*output_period) : output.credit_us>=2u*output_period)
        __atomic_store_n(&output.failed,1u,__ATOMIC_RELEASE);
}

static u32 video_graph(u32 ctx)
{
    const int variable=vfr_active(), closing=variable && vfr_input_closed();
    /* Keep the upload interception through stop even as native capture
     * changes phase. The rest of the graph callback still runs. */
    if (!__atomic_load_n(&output.enabled,__ATOMIC_ACQUIRE) ||
        (!closing && ((powering_off() && !variable) || !recording() || !target_sensor())) ||
        !video_ram(ctx,0x78u)) return CALL(GRAPH_NATIVE,u32,u32)(ctx);
    const u32 task=WORD(ctx+0x0cu);
    if (!video_ram(task,0xacu) || BYTE(task+0xdu)!=clip_rate->format->raw_type ||
        __atomic_exchange_n(&output.active,1u,__ATOMIC_ACQUIRE)) return CALL(GRAPH_NATIVE,u32,u32)(ctx);
    const u32 entry=__atomic_load_n(&output.enabled,__ATOMIC_ACQUIRE) &&
        (closing || !__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE)) ? (u32)graph_dispatch|1u : GRAPH_NATIVE;
    const u32 result=CALL(entry,u32,u32)(ctx);
    __atomic_store_n(&output.active,0u,__ATOMIC_RELEASE);
    return result;
}

static int install_graph(void)
{
    if (WORD(GRAPH_SLOT)==(u32)video_graph) return 1;
    if (WORD(GRAPH_SLOT)!=GRAPH_NATIVE) return 0;
    if (!graph_prepared) {
        const u32 code=(u32)graph_dispatch;
        if (copy_code(graph_dispatch,GRAPH_NATIVE&~1u,GRAPH_CODE,0xc22adcebu)) return 0;
        /* Relocate the two external calls and the two PC-relative constants. */
        write_call(code+0x3cu,code+0x6cu,0x10484bf9u);
        write_call(code+0x52u,code+0x74u,(u32)graph_upload);
        *(volatile unsigned short *)(code+0x56u)=0x4a03u;
        *(volatile unsigned short *)(code+0x5au)=0x4803u;
        *(volatile u32 *)(code+0x64u)=WORD(0x1026a224u);
        *(volatile u32 *)(code+0x68u)=WORD(0x1026a230u);
        clean_code(graph_dispatch,sizeof(graph_dispatch));
        sync_code();
        graph_prepared=1;
    }
    return z72_movie_hook_replace(GRAPH_SLOT,GRAPH_NATIVE,(u32)video_graph);
}

static void uninstall_graph(void)
{
    z72_movie_hook_replace(GRAPH_SLOT,(u32)video_graph,GRAPH_NATIVE);
}

#endif
