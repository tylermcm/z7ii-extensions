/* SPDX-License-Identifier: MIT */
#include "movie_raster.h"
#include "movie_frame_buffer.h"

static void og_record_raster_rect(__typeof__(raster) *rect,u32 source,u32 dest,u32 rows,
                                  u32 src_pitch,u32 dst_pitch,u32 width)
{
    rect->format=1u;
    rect->src_pitch=(unsigned short)src_pitch;
    rect->width=(unsigned short)width;
    rect->dst_pitch=(unsigned short)dst_pitch;
    rect->rows=(unsigned short)rows;
    rect->source=source;
    rect->dest=dest;
}

#include "open_gate_raster_pair.h"

enum {
    OG_RECORD_WORK_SLOTS=10u, OG_RECORD_SHOT_RESERVE=6u<<20,
    OG_RECORD_SLOTS=18u,
    OG_RECORD_MIN_SLOTS=2u, OG_RECORD_NO_SLOT=OG_RECORD_SLOTS,
    OG_RECORD_QUEUE=0xb1f58e04u,
    OG_RECORD_MUTEX=0xb1811778u, OG_RECORD_LAST=0xb1d41ca0u,
    OG_RECORD_BATCH=LIVE_CODEC_STATE+0x40u, OG_RECORD_QUEUE_SLOTS=60u,
    OG_RECORD_EVENTS=0xb1f58dd8u, OG_RECORD_DRIVER=LIVE_CODEC_STATE+0x34u,
    OG_RECORD_NOTICE=0x104a22f5u, OG_RECORD_MODE=LIVE_CODEC_PARAMS+0x10u,
    OG_RECORD_LANE=0xb1d41f08u, OG_RECORD_TASK_SLOT=0xb1f58dfcu,
    OG_RECORD_TASK_NATIVE=0x10485e77u, OG_RECORD_ARGS=0xb1f58e50u, OG_RECORD_GROUP=3u
};
static struct {
    struct z72_buffer storage;
    u32 lease,y,uses,pending,repeated;
} og_record_frames[OG_RECORD_SLOTS];
static u32 og_record_count,og_record_timeout,og_record_busy,og_record_latest;
static u32 og_record_retired_slot;
static u32 og_record_last_request,og_record_notice_slot,og_record_mode,og_record_mode_changed;
static u32 og_record_drain_pending;
/* A preview job borrows one already-copied recorder input until its read ends. */
static u32 og_full_pin;
static void og_full_offer(u32 slot);

enum {
    OG_NATIVE_POOL=0x0fu, OG_NATIVE_POOL_CONFIG=0xb1d6b6acu+0x2f70u*OG_NATIVE_POOL,
    OG_NATIVE_POOL_BASE=0xcc700000u, OG_NATIVE_POOL_END=0xdbb1d000u,
    OG_NATIVE_POOL_UNIT=0x34c800u, OG_NATIVE_RAW_HEADROOM=0x056ac000u
};
static u32 og_record_pool_first=OG_RECORD_SLOTS;

static void og_record_free_slot(u32 slot)
{
    if (og_record_frames[slot].lease) {
        CALL(0x10298c61u,void,u32,u32)(og_record_frames[slot].lease,OG_NATIVE_POOL);
        og_record_frames[slot].lease=0;
    } else z72_buffer_release(&og_record_frames[slot].storage);
}

static void og_record_discard(void)
{
    const u32 pending=load(&og_record_timeout);
    for (u32 i=0;i<og_record_count;++i) {
        /* Retain the original handle until Raster returns. Re-arm is
         * blocked by og_record_timeout, so this slot cannot be reused. */
        if (i+1u==pending) og_record_retired_slot=pending;
        else og_record_free_slot(i);
    }
    og_record_count=0;
    og_record_pool_first=OG_RECORD_SLOTS;
    store(&og_record_pool_retiring,0u);
}

/* Own og_record_busy while consuming a late terminal reply. Its frame is
 * discarded even on success. Only the next work item can provide fresh pixels. */
static int og_record_reap_copy(void)
{
    if (!load(&og_record_timeout)) return 1;
    if (og_raster_pair_pending) {
        og_raster_pair_collect(0u);
        if (og_raster_pair_pending) return 0;
    } else
    if (!raster_wait(1u)) return 0;
    if (og_record_retired_slot) {
        og_record_free_slot(og_record_retired_slot-1u);
        og_record_retired_slot=0;
    }
    __atomic_fetch_add(&og_record_trace[OG_REC_COPY_RECOVERED],1u,__ATOMIC_RELAXED);
    store(&og_record_timeout,0u);
    return 1;
}

static void og_record_neutral(u32 y)
{
    for (u32 a=y;a<y+NATIVE_2K_UV;a+=4u) WORD(a)=0x10101010u;
    for (u32 a=y+NATIVE_2K_UV;a<y+NATIVE_2K_SLOT;a+=4u) WORD(a)=0x80808080u;
    CALL(0x1034fa5du,void,u32,u32)(y,NATIVE_2K_SLOT);
}

static void og_record_release_native_slots(void)
{
    if (!load(&og_record_pool_retiring) || load(&live_codec_active) ||
        __atomic_exchange_n(&og_record_busy,1u,__ATOMIC_ACQUIRE)) return;
    const u32 first=og_record_pool_first;
    /* The codec has stopped, but a late Raster write or the preview
     * worker may still hold a private destination. */
    if (!load(&og_record_timeout) && load(&og_full_pin)<=first) {
        while (og_record_count>first)
            og_record_free_slot(--og_record_count);
        if (og_record_latest>=first) og_record_latest=0u;
        og_record_pool_first=OG_RECORD_SLOTS;
        store(&og_record_pool_retiring,0u);
    }
    store(&og_record_busy,0u);
}

static void og_record_retire_native_slots(void)
{
    if (og_record_count<=og_record_pool_first) return;
    store(&og_record_pool_retiring,1u);
    og_record_release_native_slots();
}

static void og_record_neutral_padding(u32 y,u32 rows,u32 end,u32 tone)
{
    /* Raster overwrites every visible pixel before submitting a slot. The
     * encoder also reads coded padding, including the gap before UV. */
    for (u32 row=0;row<rows;++row)
        for (u32 offset=MIPU_WIDTH;offset<NATIVE_2K_PITCH;offset+=2u)
            HALF(y+row*NATIVE_2K_PITCH+offset)=tone;
    for (u32 pos=y+rows*NATIVE_2K_PITCH;pos<end;pos+=4u) WORD(pos)=tone|(tone<<16);
    CALL(0x1034fa5du,void,u32,u32)(y,end-y);
}

static u32 og_record_take_native_slot(u32 slot)
{
    /* Region 0x0f is initialized from the boot-common memory table.
     * Lease variable blocks just as the native still pipeline does. */
    if (WORD(0xb26b4b50u+4u*OG_NATIVE_POOL)!=OG_NATIVE_POOL_BASE ||
        WORD(OG_NATIVE_POOL_CONFIG+8u)!=OG_NATIVE_POOL_UNIT ||
        BYTE(OG_NATIVE_POOL_CONFIG+0xdu)!=1u || BYTE(OG_NATIVE_POOL_CONFIG+0x2f28u)!=1u ||
        !CALL(0x10298d15u,u32,u32,u32)(OG_NATIVE_POOL,OG_NATIVE_RAW_HEADROOM)) return 0u;

    const u32 context=(u32)&og_record_frames[slot];
    const u32 lease=CALL(0x10298bebu,u32,u32,u32,u32)(context,OG_NATIVE_POOL,NATIVE_2K_SLOT);
    if (!lease) return 0u;
    const u32 node=known_ram(lease,8u) && WORD(lease)==context ? WORD(lease+4u) : 0u;
    if (known_ram(node,12u) && WORD(node+8u)==lease) {
        const u32 address=WORD(node),capacity=WORD(node+4u);
        if (address>=OG_NATIVE_POOL_BASE && address<OG_NATIVE_POOL_END && !(address&511u) &&
            capacity>=NATIVE_2K_SLOT && capacity<=OG_NATIVE_POOL_END-address &&
            z72_raw_identity_span(address,NATIVE_2K_SLOT) &&
            CALL(0x10298d15u,u32,u32,u32)(OG_NATIVE_POOL,OG_NATIVE_RAW_HEADROOM)) {
            og_record_frames[slot].lease=lease;
            return address;
        }
    }
    CALL(0x10298c61u,void,u32,u32)(lease,OG_NATIVE_POOL);
    return 0u;
}

static void og_record_prepare_native_slots(void)
{
    if (load(&og_record_pool_retiring)) return;
    og_record_pool_first=og_record_count;
    while (og_record_count<OG_RECORD_SLOTS) {
        const u32 y=og_record_take_native_slot(og_record_count);
        if (!y) break;
        og_record_neutral_padding(y,MIPU_HEIGHT,y+NATIVE_2K_UV,0x1010u);
        og_record_neutral_padding(y+NATIVE_2K_UV,MIPU_HEIGHT/2u,y+NATIVE_2K_SLOT,0x8080u);
        og_record_frames[og_record_count].y=y;
        og_record_frames[og_record_count].uses=0u;
        store(&og_record_frames[og_record_count].pending,0u);
        store(&og_record_frames[og_record_count].repeated,0u);
        ++og_record_count;
    }
}

static int og_record_prepare(u32 choice)
{
    if (og_burst(choice)) {
        /* The private recorder supplies one immutable frame for both FX burst modes. */
        struct z72_buffer *const storage=&og_record_frames[0].storage;
        if (!z72_buffer_acquire_local(storage,NATIVE_2K_SLOT,512u,0u)) return 0;
        og_record_frames[0].y=(u32)storage->data;
        og_record_neutral(og_record_frames[0].y);
        og_record_count=1u;
        return 1;
    }
    while (og_record_count<OG_RECORD_WORK_SLOTS) {
        const u32 i=og_record_count;
        /* These slots survive in standby alongside movie screenshots. */
        struct z72_buffer *storage=&og_record_frames[i].storage;
        if (!z72_movie_frame_acquire(storage,NATIVE_2K_SLOT,OG_RECORD_SHOT_RESERVE)) break;
        const u32 y=(u32)storage->data;
        og_record_frames[i].y=y;
        og_record_neutral(y);
        ++og_record_count;
    }
    return og_record_count>=OG_RECORD_MIN_SLOTS;
}

static void og_record_reset_inputs(void)
{
    og_record_latest=0;
    og_record_last_request=0;
    og_record_drain_pending=0;
    for (u32 i=0;i<og_record_count;++i) {
        og_record_frames[i].uses=0;
        store(&og_record_frames[i].pending,0u);
        store(&og_record_frames[i].repeated,0u);
    }
}

static int og_record_ready(void)
{
    const int burst=og_burst(load(&og_active_choice));
    if ((burst ? !og_record_count : og_record_count<OG_RECORD_MIN_SLOTS || !raster_ready()) ||
        !load(&native_pool_ready) || WORD(PENDING_STOP)) return 0;
    const u32 arena=native_encoder_arena(WORD(NATIVE_A8_HANDLE));
    if (!arena || WORD(arena+4u)!=NATIVE_REGION_BASE || WORD(arena+8u)!=NATIVE_REGION_MIN ||
        WORD(arena+0xcu)!=NATIVE_2K_SLOT || WORD(NATIVE_POOL_TABLE+0x34u) ||
        WORD(NATIVE_POOL_TABLE+0x30u)!=(u32)NATIVE_REGION_BASE+NATIVE_REGION_MIN) return 0;

    /* The original arena still owns the entire range. Native frame lookup
     * wraps at the reduced slot count and cannot reach this codec workspace. */
    const u32 slots=WORD(arena+0x10u);
    if (slots!=(NATIVE_REGION_MIN-LIVE_WORK_BYTES)/NATIVE_2K_SLOT) return 0;
    const u32 workspace=NATIVE_REGION_BASE+slots*NATIVE_2K_SLOT;
    if (!z72_raw_identity_span(workspace,LIVE_WORK_BYTES)) return 0;
    live_workspace=workspace;
    return 1;
}

static void og_record_task(u32 events)
{
    const int trace=(events&0x1f87u) && load(&og_record_trace[OG_REC_START_US]) &&
        !load(&og_record_trace[OG_REC_FINISH_US]);
    if (trace) {
        __atomic_fetch_or(&og_record_trace[OG_REC_TASK_EVENTS],events,__ATOMIC_RELAXED);
        if ((events&0x86u) && !load(&og_record_trace[OG_REC_FIRST_STOP_EVENTS])) {
            store(&og_record_trace[OG_REC_FIRST_STOP_EVENTS],events);
            og_trace_record_time(OG_REC_STOP_US);
        }
    }
    /* 0x104862aa copies these private arguments. 0x10485cb4 consumes
     * the same copy for both MOV_CDC configuration and recorder dispatch. */
    if ((events&7u)==1u && load(&state)==WIDE && load(&raw_kept) &&
        !load(&return_stopped) && !load(&og_record_mode_changed) &&
        !BYTE(RAW_ENCODER_PHASE) && !WORD(PENDING_STOP) && !BYTE(OG_RECORD_ARGS+0x58u) &&
        !BYTE(OG_RECORD_ARGS+0x64u) && BYTE(OG_RECORD_ARGS+0x65u)==1u &&
        BYTE(OG_RECORD_ARGS+0x66u)==1u && BYTE(OG_RECORD_ARGS+0x67u)==og_active_rate()->codec &&
        !WORD(OG_RECORD_ARGS+0x70u) && og_record_ready()) {
        BYTE(OG_RECORD_ARGS+0x65u)=0;
        store(&og_record_mode_changed,1u);
    }
    CALL(OG_RECORD_TASK_NATIVE,void,u32)(events);
    if (trace) {
        /* 0x10485e76 latches the native reason in these two bytes. */
        const u32 a=BYTE(RAW_ENCODER_PHASE+1u), b=BYTE(RAW_ENCODER_PHASE+2u);
        if (a) store(&og_record_trace[OG_REC_ENCODER_DETAIL_A],a);
        if (b) store(&og_record_trace[OG_REC_ENCODER_DETAIL_B],b);
        if ((events&4u) && !BYTE(RAW_ENCODER_PHASE)) og_trace_record_time(OG_REC_FINISH_US);
    }
}

static int og_record_try_lock(u32 mutex)
{
    const int id=(int)WORD(mutex);
    return id>0 && CALL(0x101046f8u,int,u32,u32)((u32)id,0u)==0;
}

static int og_record_batch_valid(u32 batch)
{
    return known_ram(batch,0x52u) && WORD(batch)==OG_RECORD_GROUP && HALF(batch+0x50u)==NATIVE_2K_PITCH;
}

static int og_record_batch_owns(u32 batch,u32 y)
{
    if (!batch) return 0;
    if (!og_record_batch_valid(batch)) return 1;
    for (u32 i=0;i<OG_RECORD_GROUP;++i) if (WORD(batch+8u+12u*i)==y) return 1;
    return 0;
}

static int og_record_phase_matches(u32 mode)
{
    const u32 phase=BYTE(LIVE_CODEC_STATE);
    return (mode==0u && phase==2u) || (mode==1u && phase==4u);
}

static u32 og_record_release_hook,og_record_release_active;
static u32 og_record_slot_event,og_record_slot_waiting;

static void og_record_release_input_group(void)
{
    const u32 lane=BYTE(OG_RECORD_LANE);
    if (!load(&og_record_release_active) || !og_record_phase_matches(0u) || BYTE(OG_RECORD_MODE) ||
        (lane!=1u && lane!=2u)) {
        CALL(0x104a1ec5u,void,void)();
        return;
    }
    const u32 count=og_record_count, batch=WORD(OG_RECORD_BATCH+4u*(lane-1u));
    u32 released[OG_RECORD_SLOTS]={0};
    int valid=og_record_batch_valid(batch) && WORD(OG_RECORD_LANE+4u*lane)==1u;
    for (u32 frame=0;valid && frame<OG_RECORD_GROUP;++frame) {
        const u32 planes=batch+8u+12u*frame;
        const u32 y=WORD(planes),uv=WORD(planes+4u);
        u32 slot=0;
        while (slot<count && og_record_frames[slot].y!=y) ++slot;
        valid=slot<count && uv==y+NATIVE_2K_UV &&
            ++released[slot]<=load(&og_record_frames[slot].pending);
    }
    /* The native task can reuse the descriptor while refilling this lane.
     * Only the captured references belong to the completed input group. */
    CALL(0x104a1ec5u,void,void)();
    if (!valid) {
        __atomic_fetch_add(&og_record_trace[OG_REC_RELEASE_INVALID],1u,__ATOMIC_RELAXED);
        store(&og_record_release_active,0u);
        return;
    }
    /* This is the sole completion task. The writer can only add references
     * while a slot's count remains nonzero. */
    int freed=0;
    for (u32 i=0;i<count;++i)
        if (released[i]) freed|=!__atomic_sub_fetch(&og_record_frames[i].pending,released[i],__ATOMIC_ACQ_REL);
    if (freed && load(&og_record_slot_waiting))
        CALL(0x103610cdu,void,u32 *,u32)(&og_record_slot_event,1u);
}

static void og_record_install_release(void)
{
    static const struct z72_inline_site site={
        .site=0x104a2738u,.original=0xfbc4f7ffu,.continuation=0xd50f05e8u,.island=0x100ffd58u
    };
    if (load(&og_record_release_hook)!=Z72_INLINE_READY)
        store(&og_record_release_hook,z72_inline_call_install(&site,(u32)og_record_release_input_group));
    if (load(&og_record_release_hook)==Z72_INLINE_READY && (int)og_record_slot_event<=0)
        CALL(0x10361083u,void,u32 *)(&og_record_slot_event);
}

static void og_record_ack(u32 batch,u32 mode)
{
    if (!og_record_batch_valid(batch)) return;
    /* Mode 1 can fill missing entries from the last source. Credit at most
     * one use for each address and keep the group-tail address leased. */
    const u32 fallback=mode ? WORD(batch+32u) : 0u;
    for (u32 i=0;i<og_record_count;++i) {
        const u32 y=og_record_frames[i].y;
        if (y==fallback || (mode && load(&og_record_frames[i].repeated))) continue;
        u32 matches=0;
        for (u32 frame=0;frame<OG_RECORD_GROUP;++frame) {
            const u32 planes=batch+8u+12u*frame;
            if (WORD(planes)==y && WORD(planes+4u)==y+NATIVE_2K_UV) ++matches;
        }
        const u32 consumed=mode && matches ? 1u : matches;
        u32 *const pending=&og_record_frames[i].pending;
        u32 left=load(pending);
        if (consumed && consumed<=left)
            __atomic_compare_exchange_n(pending,&left,left-consumed,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
}

static u32 og_record_notice(u32 device,u32 notice)
{
    if (load(&og_record_notice_slot)==device+4u && known_ram(notice&~3u,4u) &&
        !BYTE(OG_RECORD_LANE)) {
        const u32 mode=BYTE(OG_RECORD_MODE), type=BYTE(notice);
        if (og_record_phase_matches(mode) && (type==2u || type==3u)) {
            const u32 lane=type-2u;
            if (mode || WORD(OG_RECORD_LANE+4u+4u*lane)==1u)
                og_record_ack(WORD(OG_RECORD_BATCH+4u*lane),mode);
        }
    }
    return CALL(OG_RECORD_NOTICE,u32,u32,u32)(device,notice);
}

static void og_record_attach_notice(void)
{
    const u32 driver=WORD(OG_RECORD_DRIVER);
    og_record_mode=BYTE(OG_RECORD_MODE);
    if (load(&og_record_release_hook)==Z72_INLINE_READY && og_high_rate(load(&og_active_choice)) &&
        og_isp_ring_active() && !og_record_mode && !BYTE(OG_RECORD_ARGS+0x64u)) {
        if (!og_burst(load(&og_active_choice))) og_record_prepare_native_slots();
        store(&og_record_trace[OG_REC_POOL_SLOTS],og_record_count>og_record_pool_first ?
              og_record_count-og_record_pool_first : 0u);
        store(&og_record_release_active,1u);
        return;
    }
    if (!known_ram(driver,0x44u) || og_record_mode>1u) return;
    if (z72_movie_hook_replace(driver+4u,OG_RECORD_NOTICE,(u32)og_record_notice)) {
        store(&og_record_notice_slot,driver+4u);
    }
}

static void og_record_detach_notice(void)
{
    store(&og_record_release_active,0u);
    const u32 slot=__atomic_exchange_n(&og_record_notice_slot,0u,__ATOMIC_ACQ_REL);
    if (!slot || slot!=WORD(OG_RECORD_DRIVER)+4u) return;
    z72_movie_hook_replace(slot,(u32)og_record_notice,OG_RECORD_NOTICE);
}

static int og_record_queue_owns(u32 entries,u32 y)
{
    for (u32 i=0;i<OG_RECORD_QUEUE_SLOTS;++i) {
        const u32 entry=entries+i*8u;
        if (!WORD(entry)) continue;
        const u32 descriptor=WORD(entry+4u);
        if (!known_ram(descriptor,32u)) return -1;
        if (WORD(descriptor+0x14u)==y) return 1;
    }
    return 0;
}

static u32 og_record_slot(void)
{
    u32 slot=OG_RECORD_NO_SLOT, early=OG_RECORD_NO_SLOT;
    if (load(&og_record_release_active)) {
        /* Mode 0 dequeues exact groups of three. The output queue keeps
         * older descriptors for retirement without reading their pixels. */
        if (!BYTE(OG_RECORD_MODE) && (BYTE(LIVE_CODEC_STATE)==1u || og_record_phase_matches(0u))) {
            for (u32 i=0;i<og_record_count;++i)
                if (i!=og_record_latest && load(&og_full_pin)!=i+1u &&
                    !load(&og_record_frames[i].pending)) return i;
        }
        return slot;
    }
    if (!og_record_try_lock(OG_RECORD_MUTEX)) return slot;
    if (og_record_try_lock(OG_RECORD_QUEUE+0x20u)) {
        const u32 entries=WORD(OG_RECORD_QUEUE+0x10u);
        if (WORD(OG_RECORD_QUEUE)==2u && WORD(OG_RECORD_QUEUE+4u)==OG_RECORD_QUEUE_SLOTS &&
            WORD(OG_RECORD_QUEUE+8u)==32u && known_ram(entries,OG_RECORD_QUEUE_SLOTS*8u)) {
            const u32 hook=load(&og_record_notice_slot);
            const u32 mode=BYTE(OG_RECORD_MODE);
            const int can_reclaim=hook && hook==WORD(OG_RECORD_DRIVER)+4u &&
                WORD(hook)==(u32)og_record_notice && mode==og_record_mode &&
                og_record_phase_matches(mode);
            for (u32 i=0;i<og_record_count;++i) {
                if (i==og_record_latest) continue;
                if (load(&og_full_pin)==i+1u) continue;
                const u32 y=og_record_frames[i].y;
                if (!og_record_frames[i].uses) {
                    slot=i;
                    break;
                }
                if (WORD(OG_RECORD_LAST)==y || og_record_batch_owns(WORD(OG_RECORD_BATCH),y) ||
                    og_record_batch_owns(WORD(OG_RECORD_BATCH+4u),y)) continue;
                const int queued=og_record_queue_owns(entries,y);
                if (!queued) {
                    slot=i;
                    break;
                }
                if (queued>0 && early==OG_RECORD_NO_SLOT && can_reclaim && !load(&og_record_frames[i].pending) &&
                    (!mode || !load(&og_record_frames[i].repeated))) early=i;
            }
        }
        CALL(0x10360f13u,void,u32)(OG_RECORD_QUEUE+0x20u);
    }
    CALL(0x10360f13u,void,u32)(OG_RECORD_MUTEX);
    if (slot==OG_RECORD_NO_SLOT && early!=OG_RECORD_NO_SLOT) {
        slot=early;
    }
    return slot;
}

enum { OG_FRAME_BUDGET_US=19000u, OG_UV_RESERVE_US=2000u };

static u32 og_record_wait_slot_event(u32 safe)
{
    /* Reserve the primary lock retries and the secondary Raster start window. */
    enum { WAIT_MAX_US=14000u, COPY_RESERVE_US=16000u };
    const u32 started=clock_us(), copy_cutoff=safe-COPY_RESERVE_US;
    const u32 limit=started+WAIT_MAX_US;
    const u32 cutoff=(int)(copy_cutoff-limit)<0 ? copy_cutoff : limit;
    u32 slot=OG_RECORD_NO_SLOT;
    store(&og_record_slot_waiting,1u);
    do {
        /* Clear before rescanning so a completion between the scan and sleep is retained. */
        CALL(0x103610d3u,void,u32 *,u32)(&og_record_slot_event,1u);
        if (!load(&og_record_release_active) || !raw_capture_active() || (int)(cutoff-clock_us())<0) break;
        slot=og_record_slot();
        if (slot!=OG_RECORD_NO_SLOT) break;
        const int remaining=(int)(cutoff-clock_us());
        if (remaining<1000 || !CALL(0x10361117u,int,u32 *,u32,u32 *,u32)(
            &og_record_slot_event,1u,0,(u32)remaining/1000u)) break;
    } while (1);
    store(&og_record_slot_waiting,0u);
    return slot;
}

static u32 og_record_wait_slot(void)
{
    const u32 started=clock_us();
    const u32 limit=6000u;
    do {
        CALL(0x103dc539u,void,u32)(1u);
        if (!load(&og_record_release_active) || !raw_capture_active()) break;
        const u32 slot=og_record_slot();
        if (slot!=OG_RECORD_NO_SLOT) {
            return slot;
        }
    } while (clock_us()-started<limit);
    return OG_RECORD_NO_SLOT;
}

static u32 og_record_raster_copy(u32 source,u32 dest,u32 rows,u32 src_pitch,u32 dst_pitch,u32 width,
                                 u32 deadline,u32 reserve)
{
    u32 timeout=12u;
    if (deadline) {
        const int remaining=(int)(deadline-clock_us())-(int)reserve;
        if (remaining<1000) {
            return 2u;
        }
        const u32 allowed=(u32)remaining/1000u, limit=reserve ? 15u : 12u;
        timeout=allowed<limit ? allowed : limit;
    }
    og_record_raster_rect(&raster,source,dest,rows,src_pitch,dst_pitch,width);
    CALL(0x103610d3u,void,u32 *,u32)(&raster_event,3u);
    CALL(0x10389f7du,void,void *)(&raster_message);
    return raster_wait(timeout);
}

static int og_record_copy(u32 slot,u32 source,u32 deadline)
{
    if (!og_record_reap_copy() || !raster_ready()) return 0;
    if (BYTE(RASTER_MODE)==1u) {
        if ((int)WORD(RASTER_GATE)<=0 || !CALL(0x10360f2fu,int,u32,u32)(RASTER_GATE,1u)) {

            return 0;
        }
        CALL(0x10360f13u,void,u32)(RASTER_GATE);
    }
    const u32 fallback_bank=deadline && og_isp_ring_active() ? og_isp_ring_slot(source) : RAW_SLOT_COUNT;
    const u32 fallback_generation=fallback_bank<RAW_SLOT_COUNT ? load(&og_isp_written[fallback_bank]) : 0u;
    int locked=CALL(0x10360f2fu,int,u32,u32)(RASTER_LOCK,1u);
    if (!locked && deadline && (int)(deadline-clock_us())>=3000 && og_isp_ring_active() && raw_capture_active()) {
        locked=CALL(0x10360f2fu,int,u32,u32)(RASTER_LOCK,2u);
    }
    if (!locked) {
        if (fallback_bank<RAW_SLOT_COUNT) {
            const u32 result=og_raster_secondary_copy(source,og_record_frames[slot].y,
                                                       fallback_bank,fallback_generation,deadline);
            if (result==1u) {
                __atomic_fetch_add(&og_record_trace[OG_REC_RASTER_SECONDARY_OK],1u,__ATOMIC_RELAXED);
                return 1;
            }
            if (!result) {
                /* The ordinary Raster reaper owns the slot until the late reply. */
                store(&og_record_timeout,slot+1u);
                __atomic_fetch_add(&og_record_trace[OG_REC_COPY_TIMEOUT],1u,__ATOMIC_RELAXED);
            }
        }

        return 0;
    }
    const u32 isp_slot=og_isp_ring_active() ? og_isp_ring_slot(source) : RAW_SLOT_COUNT;
    const u32 generation=isp_slot<RAW_SLOT_COUNT ? load(&og_isp_written[isp_slot]) : 0u;
    if (og_isp_copy_conflict(isp_slot,generation,source)) {
        CALL(0x10360f13u,void,u32)(RASTER_LOCK);

        return 0;
    }
    const u32 y=og_record_frames[slot].y;
    u32 event;
    {
        const int eligible=deadline && isp_slot<RAW_SLOT_COUNT && raw_capture_active() &&
            (int)(deadline-clock_us())>=1000;
        const int paired=eligible && og_raster_uv_acquire();
        if (paired) {
            event=og_raster_pair_copy(source,y,deadline);
            CALL(0x10360f13u,void,u32)(OG_RASTER_UV_LOCK);
        } else
        {
            const u32 reserve=OG_UV_RESERVE_US;
            const u32 pitch=mipu_record_pitch();
            event=og_record_raster_copy(source,y,MIPU_HEIGHT,pitch,NATIVE_2K_PITCH,MIPU_WIDTH,deadline,reserve);
            if (event==1u) {
                const int active=raw_capture_active();
                event=active ? og_record_raster_copy(source+mipu_record_uv(),y+NATIVE_2K_UV,
                                                     MIPU_HEIGHT/2u,pitch,NATIVE_2K_PITCH,MIPU_WIDTH,
                                                     deadline,0u) : 2u;
            }
        }
    }
    CALL(0x10360f13u,void,u32)(RASTER_LOCK);
    if (event==1u && og_isp_copy_conflict(isp_slot,generation,source)) {

        return 0;
    }
    if (!event) {
        store(&og_record_timeout,slot+1u);
        __atomic_fetch_add(&og_record_trace[OG_REC_COPY_TIMEOUT],1u,__ATOMIC_RELAXED);
    }
    return event==1u;
}

static u32 og_record_frame(u32 work,u32 request)
{
    if (!request || request==og_record_last_request || !raw_capture_active() || !mipu_work(work)) {
        return OG_RECORD_NO_SLOT;
    }
    const u32 descriptor_pointer=work+0x94u;
    const u32 desc=WORD(descriptor_pointer);
    if (!known_ram(desc,MIPU_PAYLOAD) || !mipu_stock_slot(desc,mipu_base))
        return OG_RECORD_NO_SLOT;
    const u32 source=WORD(desc+0x2cu);
    if (!z72_raw_identity_span(source,mipu_record_uv()+mipu_record_pitch()*(MIPU_HEIGHT/2u)))
        return OG_RECORD_NO_SLOT;
    u32 deadline=0u;
    if (load(&og_record_release_active)) deadline=(clock_us()+OG_FRAME_BUDGET_US)|1u;
    u32 slot=og_record_slot();
    if (slot==OG_RECORD_NO_SLOT && deadline) {
        const u32 bank=og_isp_ring_active() ? og_isp_ring_slot(source) : RAW_SLOT_COUNT;
        const u32 safe=bank<RAW_SLOT_COUNT && (int)og_record_slot_event>0 ?
            og_raster_grace_deadline(source,deadline) : 0u;
        if (safe) {
            const u32 generation=load(&og_isp_written[bank]);
            slot=og_record_wait_slot_event(safe);
            if (slot!=OG_RECORD_NO_SLOT && og_isp_copy_conflict(bank,generation,source)) {
                __atomic_fetch_add(&og_record_trace[OG_REC_COPY_FAILED],1u,__ATOMIC_RELAXED);
                return OG_RECORD_NO_SLOT;
            }
        } else
        slot=og_record_wait_slot();
    }
    if (slot==OG_RECORD_NO_SLOT) {
        __atomic_fetch_add(&og_record_trace[OG_REC_NO_SLOT],1u,__ATOMIC_RELAXED);
        return OG_RECORD_NO_SLOT;
    }
    if (!og_record_copy(slot,source,deadline)) {
        __atomic_fetch_add(&og_record_trace[OG_REC_COPY_FAILED],1u,__ATOMIC_RELAXED);
        return OG_RECORD_NO_SLOT;
    }
    /* Measure the high-rate pipeline without the optional per-frame CPU correction. */
    if (og_active_rate()->label<=30u && !og_band_correct(og_record_frames[slot].y)) {
        __atomic_fetch_add(&og_record_trace[OG_REC_BAND_TIMEOUT],1u,__ATOMIC_RELAXED);
        return OG_RECORD_NO_SLOT;
    }
    if (!raw_capture_active() || WORD(work+8u)!=request || WORD(descriptor_pointer)!=desc ||
        WORD(desc+0x2cu)!=source) {
        return OG_RECORD_NO_SLOT;
    }
    store(&og_record_frames[slot].pending,0u);
    store(&og_record_frames[slot].repeated,0u);
    return slot;
}

static void og_record_enqueue(u32 slot,int fresh)
{
    const u32 y=og_record_frames[slot].y;
    const u32 image[]={2u|(NATIVE_2K_PITCH<<16),NATIVE_2K_PITCH|(NATIVE_2K_PITCH<<16),
        NATIVE_2K_ROWS|(NATIVE_2K_PITCH<<16),NATIVE_2K_ROWS,0u,y,y+NATIVE_2K_UV,0u};
    /* Same writer mutex and first-frame descriptor as 0x10486376. Record
     * the input reference before the recorder can dequeue the entry. */
    const int burst=og_burst(load(&og_active_choice));
    int queued=0;
    if (CALL(0x10360f19u,int,u32)(OG_RECORD_MUTEX)) {
        /* 0x10486382 gates native uploads on the encoder byte. The
         * recorder can remain in phase 2 after the encoder has retired. */
        const u32 phase=burst ? BYTE(RAW_ENCODER_PHASE) : BYTE(RAW_MOVIE_PHASE);
        if (burst && phase==1u && BYTE(RAW_MOVIE_PHASE)==1u && !WORD(PENDING_STOP)) {
            /* Keep the hidden recorder running on a private neutral surface. */
            const u32 depth=CALL(0x10550d43u,u32,u32,u32)(OG_RECORD_QUEUE,0u)+
                            CALL(0x10550d43u,u32,u32,u32)(OG_RECORD_QUEUE,1u);
            if (depth>=2u*OG_RECORD_GROUP) {
                CALL(0x10360f13u,void,u32)(OG_RECORD_MUTEX);
                return;
            }
        }
        if (phase && phase!=3u) {
            queued=CALL(0x10550bb3u,int,u32,u32,const u32 *)(OG_RECORD_QUEUE,0u,image);
            if (queued) {
                /* A cached repeat is indistinguishable from a genuine
                 * repeat in a mode-1 batch. Wait for retirement in that case. */
                if (!fresh) store(&og_record_frames[slot].repeated,1u);
                __atomic_add_fetch(&og_record_frames[slot].pending,1u,__ATOMIC_RELEASE);
                og_record_frames[slot].uses=1u;
                __atomic_fetch_add(&og_record_trace[fresh ? OG_REC_FRESH : OG_REC_REPEAT],1u,__ATOMIC_RELAXED);
                /* The native mux trims the old frames fed to the encoder during stop. */
                if (!fresh && og_high_rate(load(&og_active_choice)) && BYTE(RAW_ENCODER_PHASE)>=2u)
                    __atomic_fetch_add(&og_record_trace[OG_REC_STOP_PADDING],1u,__ATOMIC_RELAXED);
            } else {
                __atomic_fetch_add(&og_record_trace[OG_REC_INPUT_QUEUE_FULL],1u,__ATOMIC_RELAXED);
                og_trace_record_time(OG_REC_INPUT_QUEUE_FULL_US);
                CALL(0x103606e5u,void,u32,u32)(OG_RECORD_EVENTS,0x400u);
            }
        }
        CALL(0x10360f13u,void,u32)(OG_RECORD_MUTEX);
    }
    /* MOV_CDC loads three inputs per lane. Leave steady-state completion
     * notifications active and only add a recorder wake for a full group. */
    if (queued && (!burst || BYTE(RAW_ENCODER_PHASE)<3u) && !BYTE(OG_RECORD_MODE) && ++og_record_drain_pending>=OG_RECORD_GROUP &&
        !WORD(PENDING_STOP) &&
        (int)WORD(OG_RECORD_EVENTS+0x20u)>0 &&
        !CALL(0x103606e5u,u32,u32,u32)(OG_RECORD_EVENTS,0x10u)) {
        og_record_drain_pending=0;
    }
}

int z72_og_burst_source_valid(u32 source,u32 generation)
{
    const u32 slot=og_isp_ring_slot(source);
    return og_isp_ring_active() && slot<RAW_SLOT_COUNT &&
        WORD(OG_ISP_WRITER_READBACK)!=source && load(&og_isp_written[slot])==generation;
}

static void og_burst_offer_frame(u32 work)
{
    if (!mipu_work(work)) return;
    const u32 desc=WORD(work+0x94u);
    if (!known_ram(desc,MIPU_PAYLOAD) || !mipu_stock_slot(desc,mipu_base)) return;
    const u32 source=WORD(desc+0x2cu),slot=og_isp_ring_slot(source);
    const u32 span=MIPU_PITCH*MIPU_BURST_ROWS*3u/2u;
    if (slot>=RAW_SLOT_COUNT || !z72_raw_identity_span(source,span)) return;
    const u32 generation=load(&og_isp_written[slot]);
    if (!generation || !z72_og_burst_source_valid(source,generation)) return;
    z72_c_series_offer(source,source+mipu_record_uv(),MIPU_PITCH,WORD(work+0x34u),generation);
}

static void og_record_burst_upload(u32 work)
{
    if (!og_record_count) return;
    if (!raw_capture_active()) {
        if (og_record_last_request) og_record_enqueue(0u,0);
        return;
    }
    const u32 id=WORD(work+8u);
    if (!id || id==og_record_last_request) return;
    const int first=!og_record_last_request;
    og_record_last_request=id;
    og_burst_offer_frame(work);
    /* The recorder owns slot zero for as long as its normal references live. */
    og_record_enqueue(0u,first);
}

static void og_record_upload(const u32 *request,u32 work)
{
    if (request[1]!=1u || request[2] || !known_ram(work,0x148u) ||
        request[0]!=WORD(work+0xa8u)+0x18u || __atomic_exchange_n(&og_record_busy,1u,__ATOMIC_ACQUIRE)) return;
    if (og_burst(load(&og_active_choice))) {
        og_record_burst_upload(work);
        store(&og_record_busy,0u);
        return;
    }
    const u32 id=WORD(work+8u),slot=og_record_frame(work,id);
    if (slot!=OG_RECORD_NO_SLOT) {
        og_record_last_request=id;
        og_record_latest=slot;
    }
    if (load(&og_record_release_active) && !og_record_last_request) {
        store(&og_record_busy,0u);
        return;
    }
    og_record_enqueue(og_record_latest,slot!=OG_RECORD_NO_SLOT);
    if (slot!=OG_RECORD_NO_SLOT) og_full_offer(slot);
    store(&og_record_busy,0u);
}
