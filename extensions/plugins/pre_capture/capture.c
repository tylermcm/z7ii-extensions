/* SPDX-License-Identifier: MIT */
#include "pre_capture.h"
#include "extension_settings.h"
#include "photo_capture_hooks.h"
#include "photo_capture_state.h"
#include "services.h"
#include "card_slots.h"
#include "shutter_input.h"
#include "status_icons.h"

#define WORD(a) (*(volatile z72_u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

extern __attribute__((visibility("hidden"))) const struct z72_feature z72_pre_capture;

static z72_u32 jpeg_start_mode=2;
/* Native 161a: 0 NEF+JPEG, 1 NEF, 2 TIFF, 3 JPEG. Freeze per press. */
static z72_u32 quality_setting=0xffffffffu,quality_mask;
static z72_u32 pre_capture_type=PRE_TYPE_JPEG;
static z72_u32 body_card_route,body_card_files;
static volatile z72_u32 body_card_groups,body_card_expected,full_pending;
#define STREAM_SLOT 0xb18695b8u
#define STREAM_NATIVE 0x103b9849u
/* The native listener owns the phase and expected exposure count. */
static volatile struct {
    z72_u32 phase,units,expected,fault,progress,stop_tick,end_tick;
} stream;

#define LOAD(p) __atomic_load_n(&(p),__ATOMIC_ACQUIRE)
#define STORE(p,v) __atomic_store_n(&(p),(v),__ATOMIC_RELEASE)
#define CARD_SLOT 0xb23af25cu
#define CARD_NATIVE 0x102c109fu
#define FILE_STATE 0xb1864df8u
#define CARD_BURST 8u
#define CARD_RECORDS 512u
#define CAPTURE_CONTEXT 0xb23f6848u
#define CAPTURE_IMAGE_REVIEW (CAPTURE_CONTEXT+0x94u)
#define IMAGE_REVIEW_PROPERTY 0xb257586cu
#define CAPTURE_UI_SLOT 0xb181c5a0u
#define CAPTURE_UI_NATIVE 0x104be90bu
#define FROZEN 4u
#define CANCELLED_GENERATION 1u
#define SDK_OK 0x043a0080u
#define SDK_MISSING 0x043a0084u
static z72_u32 task_control[8];
static _Alignas(4) unsigned char task_descriptor[28];
static volatile z72_u32 enabled,half,half_latch,triggered,full_latch,control;
static volatile z72_u32 sw1_af_held;
static volatile z72_u32 enable_request; /* 0 none, 1 OFF, 2 ON pending. */
static volatile z72_u32 enable_servicing;
static volatile z72_u32 in_flight,file_done;
static volatile z72_u32 trigger_tick;
static volatile z72_u32 cycle_done;
/* A release ends the physical press even if another down arrives while files
 * are draining. Keep that edge separate from the current switch level. */
static volatile z72_u32 full_released;
static z72_u32 cycle_card_count,generation_sequence;
static z72_u32 jpeg_menu_status;
/* Scalar identities only: native writers retain all image/job ownership. */
static volatile z72_u32 card_finished,card_tracked;
static z72_u32 card_jobs[CARD_RECORDS][5]; /* request, owner, context, ID, 1 ready / 2 done */
/* 1: local writer join; 2: native peer writer's successful close notice. */
static volatile z72_u32 card_routes[CARD_RECORDS];
static z72_u32 card_images[CARD_RECORDS][5];
static volatile z72_u32 card_image_count;
static volatile z72_u32 card_peer_inflight;
static volatile z72_u32 card_image_next, card_image_seen[CARD_RECORDS];
/* Published with card_jobs[]. Native IDs survive only as scalar reservations. */
static struct {
    z72_u32 control,tick,exposure,cached;
    volatile z72_u32 discard;
    z72_u32 group;
    unsigned char date[12];
} card_queue_frames[CARD_RECORDS];
static volatile z72_u32 card_queue_pre_done,card_queue_post_seen,card_queue_cancelled;
static z72_u32 stock_shutter_sound; /* Full press left to the native capture path. */
static void clean_cache(void);
static z72_u32 reserve_frames(void);
static volatile z72_u32 release_pending;
/* Kind 1: parsed native review RPC; kind 2: native GUI event 6.
 * Only scalar display selection is retained, never a borrowed RPC pointer. */
static volatile z72_u32 review_kind,review_ready,review_value;

static z72_u32 task_result=1,io_result;
static int card_unmounted;
static z72_u32 frame_control,session_control;
static z72_u32 last_attempt;
/* Destination phases: 0 none, 1 settling, 2 submitted/ready, 3 restore. */
static z72_u32 destination_before,destination_value,destination_phase;
static z72_u32 destination_target;
static z72_u32 destination_restore_result,destination_tick;
static volatile z72_u32 peer_active;
/* Native unpacker copies rounded wire/context allocations of 0x180/0x3400. */
static _Alignas(64) unsigned char peer_wire[0x180],peer_context[0x3400];
static _Alignas(64) z72_u32 peer_record[14],peer_headers[22],peer_extra[9];
static char destination[128];

static z72_u32 tick(void) { return CALL(0x1062e59du,z72_u32,void)(); }
static void delay(z72_u32 ms) { CALL(0x103dc539u,void,z72_u32)(ms); }
static z72_u32 pre_capture_ram(z72_u32 p,z72_u32 n)
{
    return !(p&3u) && n<=0x4700000u && p>=0xb1800000u && p<=0xb5f00000u-n;
}
/* Display snapshot +1a6/+1a7 belongs to OSD redraw/visibility. Native
 * 105535a8/105536c2 deliberately invert +1a6 in the comparison snapshot.
 * Keep these exclusions for a new press; an already owned continuation uses
 * the photo context and the native SDK admission checks instead. */
static z72_u32 view_blockers(void)
{
    z72_u32 output=WORD(0xb181d3a4u)&7u,scene=BYTE(0xb181da91u);
    z72_u32 m=BYTE(0xb1824f0cu),p=BYTE(0xb1828174u);
    return (!((output==1 && scene==0) || (output==4 && scene==2))) |
        (!!BYTE(0xb1821b18u)<<1) | (!!WORD(0xb25519b8u)<<2) |
        ((m>=1 && m<=3)<<3) | ((p>=1 && p<=3)<<4) |
        (!!BYTE(0xb202c016u)<<5) | (!!BYTE(0xb202c017u)<<6);
}
static z72_u32 photo_view(void) { return !view_blockers(); }
static z72_u32 continue_held(void)
{
    return !LOAD(full_released) && LOAD(full_latch);
}
static z72_u32 pre_capture_format(void)
{
    static const unsigned char formats[]={0,3,1};
    return formats[LOAD(pre_capture_type)];
}
#include "pre_capture_af_sdk.h"
#include "pre_capture_body_queue_route.h"

static int capture_blocked(void)
{
    if (z72_photo_powering_off()) return 1;
    z72_u32 active=LOAD(in_flight);
    z72_u32 route=body_queue_route(active ? quality_setting : pre_capture_format(),0);
    if (!route) return 1;
    if (active && route!=body_card_route) return 1;
    if (CALL(0x1063c7d5u,z72_u32,z72_u32)(0x057a)!=1)
        return 1;
    if (CALL(0x104d1e8bu,z72_u32,void)()!=0x8019)
        return 1;
    return 0;
}

#include "pre_capture_ring.h"
#include "pre_capture_quality_cache.h"
static volatile z72_u32 pre_notice_id,pre_notice_pending,pre_notice_payload[5];
static void finish_pre_notice(void);
#include "pre_capture_store.h"

/* Keep the real formal-photo completion payload until the earlier reserved
 * photos have completed. Native 106d2f6c -> 106d2ebe updates the current
 * playback/catalog view; publishing older IDs after the formal ID regresses
 * that view. Never invent/replay a completion or retain its borrowed pointer.
 */
static volatile z72_u32 image_pending;
static void finish_card(z72_u32 result);
static z72_u32 card_stream_close(z72_u32 argument)
{
    z72_u32 id=WORD(argument);
    for (z72_u32 i=0;i<CARD_RECORDS;++i) {
        if (!id || LOAD(card_jobs[i][3])!=id) continue;
        if (__atomic_exchange_n(&card_image_seen[i],1,__ATOMIC_ACQ_REL)) return 1;
        /* Distinct local and peer closes can overlap. Reserve one payload
         * slot per verified native ID and publish its count after the copy. */
        z72_u32 slot=__atomic_fetch_add(&card_image_next,1,__ATOMIC_ACQ_REL);
        for (z72_u32 j=0;j<5;++j) {
            card_images[slot][j]=WORD(argument+4*j);
        }
        if (LOAD(card_routes[i])==2) {
            z72_u32 ready=1;
            if (__atomic_compare_exchange_n(&card_jobs[i][4],&ready,2,0,
                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
                finish_card(0);
            }
        }
        STORE(image_pending,2);
        __atomic_fetch_add(&card_image_count,1,__ATOMIC_ACQ_REL);
        return 1;
    }
    return 0;
}
static int defer_image(z72_u32 event,z72_u32 argument)
{
    if (LOAD(card_queue_cancelled) && !LOAD(in_flight) && event==0x041f0002u &&
        pre_capture_ram(argument,20) && CALL(0x105094e5u,z72_u32,z72_u32)(WORD(argument)))
        STORE(card_queue_cancelled,0);
    if (event==0x041f0002u && LOAD(pre_notice_id) && pre_capture_ram(argument,20) &&
        WORD(argument)==LOAD(pre_notice_id)) {
        z72_u32 empty=0;
        if (__atomic_compare_exchange_n(&pre_notice_pending,&empty,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
            for (z72_u32 i=0;i<5;++i) pre_notice_payload[i]=WORD(argument+4*i);
            STORE(pre_notice_pending,2); return 1;
        }
    }
    return event==0x041f0002u && LOAD(in_flight) &&
        pre_capture_ram(argument,20) && card_stream_close(argument);
}
static void finish_pre_notice(void)
{
    z72_u32 pending=2;
    if (__atomic_compare_exchange_n(&pre_notice_pending,&pending,3,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        z72_photo_publish_image(0x041f0002u,(z72_u32)pre_notice_payload);
        STORE(pre_notice_pending,0);
    }
    STORE(pre_notice_id,0);
}
static void finish_image_notice(void)
{
    z72_u32 pending=2;
    if (!__atomic_compare_exchange_n(&image_pending,&pending,3,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
    /* Writer callbacks may interleave. Publish native DCF IDs in increasing
     * order after the older reserved pre images, never delivery order. */
    for (z72_u32 i=0;i<card_image_count;++i) {
        z72_u32 first=i;
        for (z72_u32 j=i+1;j<card_image_count;++j)
            if ((card_images[j][0]&0x1fffffffu)<
                (card_images[first][0]&0x1fffffffu)) first=j;
        if (first!=i) for (z72_u32 j=0;j<5;++j) {
            z72_u32 tmp=card_images[i][j]; card_images[i][j]=card_images[first][j]; card_images[first][j]=tmp;
        }
        z72_photo_publish_image(0x041f0002u,(z72_u32)card_images[i]);
    }
    STORE(image_pending,0);
}

/* Preserve real physical up edges swallowed while the SDK owns capture.
 * Native 10228c94 is a synchronous callback dispatcher with no task-local
 * state. Its full/half-up callbacks only finish the original input lifecycle
 * (aa/1d/1c notifications); no synthetic down/exposure is sent here.
 * Do this after all outputs, pre writes and held completions have drained.
 */
static z72_u32 finish_input_releases(void)
{
    if (!LOAD(release_pending)) return 1;
    if (LOAD(in_flight) || LOAD(ring_busy) || LOAD(peer_active) ||
        LOAD(half) || LOAD(full_latch) || destination_phase ||
        BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
        local_control_busy() ||
        WORD(0xb23f7e70u) || WORD(0xb18698ecu) || WORD(0xb18698f0u)) {
        return 0;
    }
    z72_u32 flags=__atomic_exchange_n(&release_pending,0,__ATOMIC_ACQ_REL);
    if (flags) z72_shutter_replay(flags);
    return 1;
}


static z72_u32 hold_review(void)
{
    return LOAD(enabled) && (LOAD(half_latch) || (LOAD(control)&FROZEN) ||
        LOAD(in_flight) || LOAD(triggered) || LOAD(cycle_done));
}
static void discard_review(void)
{
    STORE(review_kind,0);
    STORE(review_ready,0);
}
static void card_queue_cancel_review(void)
{
    z72_u32 current=LOAD(control);
    do {
        if (current&FROZEN) return;
    } while (!__atomic_compare_exchange_n(&control,&current,current|CANCELLED_GENERATION,
        0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
    STORE(card_queue_cancelled,1);
    discard_review();
}

static void capture_ui_event(z72_u32 event,z72_u32 argument)
{
    /* 103e740e posts 04100021 after capture. The UI bridge maps it to
     * notice 2e, whose photo task can start review using 0308 again.
     * Keep the SDK end and the ordinary completion notices, including 43. */
    z72_u32 cancelled=event==0x04100021u &&
        (LOAD(card_queue_cancelled) || (LOAD(control)&CANCELLED_GENERATION));
    if (!cancelled) CALL(CAPTURE_UI_NATIVE,void,z72_u32,z72_u32)(event,argument);
}
static int defer_review(z72_u32 event,z72_u32 value)
{
    (void)value;
    if (event!=6) return 0;
    if (LOAD(card_queue_cancelled)) {
        discard_review();
        return 1;
    }
    if (hold_review()) {
        if (!LOAD(review_kind)) STORE(review_kind,2);
        return 1;
    }
    discard_review(); /* A newer native request supersedes ours. */
    return 0;
}

static volatile z72_u32 gate_fault;

static void finish_card(z72_u32 result)
{
    if (result) io_result=result;
    __atomic_fetch_add(&card_finished,1,__ATOMIC_ACQ_REL);
    STORE(stream.progress,tick());
}

static z72_u32 card_native_busy(void)
{
    z72_u32 mask=!!BYTE(0xb1869364u) | (!!BYTE(0xb1869365u)<<1) |
        (!!BYTE(0xb186936bu)<<2) | (local_control_busy() ?
        ((!!WORD(0xb18693a8u)<<3) | (!!WORD(0xb18693acu)<<4)) : 0);
    return mask;
}
static z72_u32 track_card(z72_u32 request,z72_u32 owner,z72_u32 context,z72_u32 id
    ,z72_u32 group,z72_u32 observed,z72_u32 observed_control
)
{
    if (!id) return CARD_RECORDS;
    if (!pre_capture_ram(context,0x3400)) return CARD_RECORDS;
    for (z72_u32 i=0;i<CARD_RECORDS;++i) {
        z72_u32 empty=0,current=LOAD(card_jobs[i][3]);
        if (current==id) return i;
        if (!current && __atomic_compare_exchange_n(&card_jobs[i][3],&empty,id,0,
                __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
            card_jobs[i][0]=request; card_jobs[i][1]=owner; card_jobs[i][2]=context;
            card_queue_frames[i].tick=observed;
            card_queue_frames[i].control=observed_control;
            card_queue_frames[i].group=group;
            for (z72_u32 j=0;j<12;++j) card_queue_frames[i].date[j]=BYTE(context+0x2864+j);
            card_queue_frames[i].exposure=WORD(context+0x2858);
            if (card_queue_frames[i].control&FROZEN) STORE(card_queue_post_seen,1);
            STORE(card_jobs[i][4],1); __atomic_fetch_add(&card_tracked,1,__ATOMIC_RELAXED);
            return i;
        }
        if (empty==id) return i; /* Another publisher claimed this identity. */
    }
    STORE(gate_fault,1); return CARD_RECORDS;
}

/* 0x102c866a emits 0030 before scheduling the native card task; 0x102c86c8
 * clears its request slot after the task signals, then emits 0031. Read only
 * while that synchronous notification owns the request, never after forwarding.
 * A single card record must reach zero with its own writer result equal to 0.
 * request+4bb4 is not a positive success flag: real successful jobs keep it 0.
 */
#include "pre_capture_body_queue_notice.h"
static int pre_capture_owns_photo_sound(void)
{
    /* Image notices can outlast the capture request and its file callbacks. */
    return (LOAD(enabled) && !LOAD(stock_shutter_sound)) || LOAD(control) ||
           LOAD(in_flight) || LOAD(cycle_done) || LOAD(release_pending);
}

enum { PRE_CAPTURE_FILE_RESULT=7, PRE_CAPTURE_PLAY_SOUND=8 };

static z72_u32 before_file_notice(z72_u32 event,z72_u32 argument)
{
    int play_sound=0;
    z72_u32 done=body_queue_notice(event,argument,&play_sound);
    return done|(play_sound ? PRE_CAPTURE_PLAY_SOUND : 0);
}

static void after_file_notice(z72_u32 result)
{
    z72_u32 done=result&PRE_CAPTURE_FILE_RESULT;
    if (done) finish_card(done==1 ? 0 : 3);
    if (result&PRE_CAPTURE_PLAY_SOUND) z72_photo_sound_notify();
}

/* Input task, not the later GUI packet callback. Native registrations 0..3
 * are half-down, full-down, full-up and half-up. Resolve each pending callback
 * before filtering; forward unrelated events in the original ascending order.
 * No file I/O, waits, capture calls or menu rendering on this task.
 */
/* The SDK dispatches physical edges, including those used by trap focus and
 * shutter sound. The pre-capture task replays only the releases it owns. */
#include "pre_capture_jpeg_input.h"
static int pre_capture_shutter(z72_u32 event,z72_u32 index)
{
    int consume=jpeg_shutter_event(event,index)!=0;
    if (event==0x1022aa5du) {
        STORE(stock_shutter_sound,!consume);
        if (!consume) STORE(card_queue_cancelled,0);
    }
    return consume;
}

static z72_u32 check_jpeg(const char *path
    ,z72_u32 format
)
{
    z72_u32 file[10],actual=0;
    _Alignas(64) unsigned char header[64];
    for (z72_u32 i=0;i<sizeof(header);++i) ((volatile unsigned char *)header)[i]=0;
    z72_u32 request[3]={1,(z72_u32)header,sizeof(header)};
    CALL(0x104d3c01u,void,z72_u32 *,const char *)(file,path);
    if (CALL(0x104d3c05u,z72_u32,z72_u32 *,z72_u32,z72_u32)(file,0,0)!=SDK_OK) return 1;
    z72_u32 result=4;
    if (file[6]>=8 && !file[7]) {
        CALL(0x1034fa29u,void,void *,z72_u32)(header,sizeof(header));
        z72_u32 read=CALL(0x104d3d83u,z72_u32,z72_u32 *,void *,z72_u32,z72_u32 *)(
            file,request,8,&actual);
        CALL(0x1034fa29u,void,void *,z72_u32)(header,sizeof(header));
        result=read!=SDK_OK || actual!=8 ? 2 :
            format==1 ? !((header[0]=='I' && header[1]=='I' && header[2]==42 && !header[3]) ||
                (header[0]=='M' && header[1]=='M' && !header[2] && header[3]==42))*3 :
            header[0]!=0xff || header[1]!=0xd8 ? 3 : 0;
    }
    if (CALL(0x104d3c91u,z72_u32,z72_u32 *)(file)!=SDK_OK) result=5;
    return result; /* Basic signature/readback only, not a full JPEG decoder. */
}

/* Read small slave metadata through the same mapping/copy services used by
 * the native unpacker. The copier requires 8-byte alignment on all operands.
 * Never dereference a slave address with the master CPU.
 */
static z72_u32 peer_read(z72_u32 address,z72_u32 bytes,z72_u32 *out)
{
    _Alignas(8) z72_u32 scratch[6];
    if ((address&3u) || !bytes || bytes>20 || address<0xc1000000u ||
        address>0xc60f0000u-24u) return 0;
    z72_u32 base=address&~7u,span=((address&7u)+bytes+7u)&~7u;
    z72_u32 mapped=CALL(0x103880e5u,z72_u32,z72_u32,z72_u32,z72_u32)(0,base,span);
    if (!mapped || mapped==0xffffffffu || (mapped&7u)) {
        return 0;
    }
    /* 10387f22 is a CPU LDRD copy, not a DMA/coherency operation. Invalidate
     * only our read-only mapped source, never clean stale foreign metadata. */
    CALL(0x1034fa29u,void,z72_u32,z72_u32)(mapped,span);
    if (!CALL(0x10387f23u,z72_u32,void *,z72_u32,z72_u32)(scratch,mapped,span)) {
        return 0;
    }
    for (z72_u32 i=0;i<bytes/4;++i) out[i]=scratch[(address&7u)/4+i];
    return 1;
}

/* Slave 0x101359e6 sends class 5/op 3 and waits for op 4. The original
 * 0x104ee9c8 unpacks the same wire layout as RAM output and calls the native
 * card assembler 0x104ef0a2, preserving source flag 1. Keep that path intact
 * using bounded module-owned metadata so its result can be observed before
 * the acknowledgement lets the slave retire its job. No source lease release.
 */
#include "pre_capture_native_queue.h"
#include "pre_capture_body_queue_store.h"
static void card_peer_dispatch(z72_u32 event,z72_u32 packet,z72_card_peer_handler native)
{
    /* Observe the full native card write and ACK lifetime. Success is
     * counted from its real close notice, not from the borrowed packet. */
    z72_u32 owned=LOAD(in_flight);
    if (owned) __atomic_fetch_add(&card_peer_inflight,1,__ATOMIC_ACQ_REL);
    if (!owned || !card_queue_peer(event,packet,native))
    {
        native(event,packet);
    }
    if (owned) __atomic_fetch_sub(&card_peer_inflight,1,__ATOMIC_ACQ_REL);
}

/* Observe the other output task before forwarding it exactly once. A card
 * job is evidence of routing, never a frame to rename, delete or adopt.
 */
static void card_dispatch(z72_u32 flags)
{
    if ((flags&1u) && LOAD(in_flight) && card_queue_local()) {
        if (flags&~1u) CALL(CARD_NATIVE,void,z72_u32)(flags&~1u);
        return;
    }
    CALL(CARD_NATIVE,void,z72_u32)(flags);
}

static z72_u32 capture_done(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return 0; /* The stock listener and writers retire the burst. */
}
#include "pre_capture_stream.h"

static void clean_cache(void)
{
    /* Reserved native identities must not outlive their only JPEG bytes.
     * OFF/failure may leave numbering gaps, never recycle these identities. */
    if (store_plan[1]>store_plan[2]) return;
    if (!ring_enter()) return;
    for (z72_u32 i=0;i<RING_SLOTS;++i) ring_release(i);
    ring_leave();
}
static z72_u32 reserve_frames(void)
{
    if (store_plan[0]) return 1;
    if (!ring_enter()) return 0;
    z72_u32 cutoff=LOAD(trigger_tick),generation=LOAD(control)&~7u;
    /* Full press is ordered against source delivery. A source accepted before
     * it may finish copying later; no later source can evict frozen frames.
     * This build measures a first image-pipeline notice window, not a proven
     * sensor-exposure window. Encoding/IPC may finish after that fixed cutoff.
     */
    ring_expire(cutoff,generation);
    body_queue_reserve();
    store_plan[0]=1;
    ring_leave(); return 1;
}
static z72_u32 commit_frames(void)
{
    if (!ring_enter()) return 0;
    if (store_plan[0]!=1) {
        if (!save_failures) ++save_failures;
        STORE(enabled,0);

        ring_leave(); return 1;
    }
    for (z72_u32 i=store_plan[2];i<store_plan[1];++i) {
        z72_u32 slot=store_order[i];
        z72_u32 result=body_queue_save(slot);
        if (result) { ++save_failures; break; }
        ++store_plan[2];
        ring_release_one(slot);
    }
    if (store_plan[2]==store_plan[1]) store_plan[0]=3;
    card_queue_cancel_expired();
    if (save_failures) STORE(enabled,0);
    ring_leave(); return 1;
}
static void complete_card_shot(void)
{
    if (!(LOAD(control)&FROZEN)) {
        clean_cache();
        card_queue_cancel_expired();
        STORE(cycle_done,2);
        STORE(full_pending,0);
        return;
    }
    if (!reserve_frames()) return;
    cycle_card_count+=body_queue_saved_groups();
    STORE(cycle_done,1);
    STORE(full_pending,0);
}

/* The native remote capture entry rejects body input already active. Owning
 * pre-capture half-down/up avoids starting the competing ordinary half-press
 * operation. Both AF sources use the native AF-only event path.
 * Match the private SDK entry's scoped local-AF exception while retaining
 * every other real admission predicate. Never clear native masks.
 */
static z72_u32 admission_ready(void)
{
    z72_u32 body_busy=CALL(0x103bbba9u,z72_u32,void)();
    z72_u32 release_busy=CALL(0x1022aebdu,z72_u32,void)();
    z72_u32 af_mask=CALL(0x1022bbd5u,z72_u32,void)();
    z72_u32 remote_busy=CALL(0x1022c8c7u,z72_u32,void)();
    if (af_mask==1 && local_af_active()) af_mask=0;
    if (body_busy || release_busy || af_mask || remote_busy) return 0;
    z72_u32 admission=CALL(0x10229fddu,z72_u32,void)();
    z72_u32 state=CALL(0x103bbb37u,z72_u32,void)();
    return admission || state==2;
}

/* 0x103b9e8c changes destination 0x1b04 only for the SDK request and
 * 0x103bbafa restores its saved value. Stage RAM destination through the
 * native property API before submitting, so native cleanup restores RAM
 * while the asynchronous file pipeline still owns the frame. Restore the
 * original setting after file completion or stopping, never a busy mask.
 */
static void restore_destination(void)
{
    if (destination_phase!=3 || BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu)) return;
    if (local_control_busy()) { destination_phase=0; return; }
    destination_value=CALL(0x1034ffbfu,z72_u32,z72_u32)(0x1b04);
    if (destination_value==destination_target && destination_before!=destination_target) {
        if (destination_restore_result==0xffffffffu)
            destination_restore_result=CALL(0x1034ffadu,z72_u32,z72_u32,z72_u32)(0x1b04,destination_before);
        destination_value=CALL(0x1034ffbfu,z72_u32,z72_u32)(0x1b04);
        if (destination_value==destination_target) return;
    }
    destination_phase=0;
}
static z72_u32 prepare_destination(z72_u32 now,z72_u32 target)
{
    restore_destination();
    if (destination_phase==3 || local_control_busy()) {
        return 0;
    }
    destination_value=CALL(0x1034ffbfu,z72_u32,z72_u32)(0x1b04);
    if (destination_phase==1 && destination_target!=target) {
        /* A full press can arrive while the first RAM write is still queued.
         * Confirm that write before issuing the opposite card destination.
         */
        if (now-destination_tick>=2000u) {
            STORE(enabled,0); destination_phase=3; restore_destination();
            return 0;
        }
        if (now-destination_tick<100u || destination_value!=destination_target) {
            return 0;
        }
        destination_phase=2;
    }
    if (!destination_phase || (destination_phase==2 && destination_target!=target)) {
        if (destination_value>2 || local_control_busy()) {
            return 0;
        }
        if (!destination_phase) destination_before=destination_value;
        destination_target=target;
        destination_tick=now;
        destination_restore_result=0xffffffffu;
        destination_phase=destination_value==target ? 2 : 1;
        if (destination_phase==1)
            CALL(0x1034ffadu,z72_u32,z72_u32,z72_u32)(0x1b04,target);
    }
    if (destination_phase==1) {
        if (now-destination_tick>=2000u) {
            STORE(enabled,0); destination_phase=3; restore_destination();
            return 0;
        }
        if (now-destination_tick<100u || destination_value!=target) {
            return 0;
        }
        destination_phase=2;
    }
    if (destination_value==target) return 1;
    STORE(enabled,0); destination_phase=3; restore_destination();
    return 0;
}

/* Match the native release menu's order for H+, including its timer override. */
static const struct {
    z72_u32 property, value, maximum;
} pre_capture_settings[] = {
    {Z72_PHOTO_SILENT, 1, 1},
    {Z72_PHOTO_SELF_TIMER, 0, 1},
    {Z72_PHOTO_RELEASE_MODE, 1, 4},
    {Z72_PHOTO_CONTINUOUS_MODE, 2, 2},
};
enum { PRE_CAPTURE_SETTINGS_COUNT=sizeof(pre_capture_settings)/sizeof(pre_capture_settings[0]) };
static z72_u32 pre_capture_saved_settings[PRE_CAPTURE_SETTINGS_COUNT];
static volatile z72_u32 pre_capture_restore_mask;

static int pre_capture_settings_idle(void)
{
    return !z72_photo_capture_owned(&z72_pre_capture) && !LOAD(in_flight) && !LOAD(control) && !LOAD(cycle_done) &&
        !LOAD(half_latch) && !LOAD(full_latch) && !LOAD(release_pending) &&
        !LOAD(ring_busy) && !LOAD(peer_active) && !LOAD(image_pending) &&
        !LOAD(pre_notice_pending) && !destination_phase && !WORD(0xb25519b8u) &&
        !z72_photo_powering_off() && z72_photo_capture_idle() &&
        !CALL(0x1022cfa7u,z72_u32,z72_u32)(0x58) && !CALL(0x1022cfa7u,z72_u32,z72_u32)(0x59);
}

static int pre_capture_preferred_card_ready(void)
{
    if (!pre_capture_saved_on()) {
        card_unmounted=0;
        return 0;
    }
    char drive=extension_settings_module_drive();
    if (!drive || !z72_ready_drive(drive=='A' ? Z72_CARD_CFB : Z72_CARD_SD)) {
        card_unmounted=1;
        return 0;
    }
    /* The host keeps the module resident. Re-arm the saved choice once the
     * same slot has mounted again and the previous capture has retired. */
    if (card_unmounted && pre_capture_settings_idle()) {
        card_unmounted=0;
        if (!LOAD(enabled)) {
            z72_u32 idle=0;
            __atomic_compare_exchange_n(&enable_request,&idle,2,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        }
    }
    return 1;
}

static int pre_capture_settings_restore(void)
{
    if (!LOAD(pre_capture_restore_mask)) return 1;
    if (!pre_capture_settings_idle()) return 0;
    for (z72_u32 i=PRE_CAPTURE_SETTINGS_COUNT;i--;) {
        z72_u32 bit=1u<<i;
        if (!(LOAD(pre_capture_restore_mask)&bit)) continue;
        if (!pre_capture_settings_idle()) return 0;
        z72_u32 property=pre_capture_settings[i].property, current=z72_photo_property(property);
        if (current>pre_capture_settings[i].maximum ||
            (current==pre_capture_settings[i].value && !z72_photo_set_property(property,pre_capture_saved_settings[i])))
            return 0;
        __atomic_fetch_and(&pre_capture_restore_mask,~bit,__ATOMIC_RELEASE);
    }
    return 1;
}

static int pre_capture_settings_prepare(void)
{
    /* As with pixel shift, enabling silent photography would clear this bracket. */
    if (z72_photo_property(Z72_PHOTO_SILENT)!=1 &&
        z72_photo_property(Z72_PHOTO_BRACKETING_TYPE)==Z72_PHOTO_FLASH_BRACKETING &&
        (z72_photo_property(Z72_PHOTO_BRACKETING_COUNT) || z72_photo_property(Z72_PHOTO_BRACKETING_PROGRAM)))
        return 0;
    for (z72_u32 i=0;i<PRE_CAPTURE_SETTINGS_COUNT;++i) {
        pre_capture_saved_settings[i]=z72_photo_property(pre_capture_settings[i].property);
        if (pre_capture_saved_settings[i]>pre_capture_settings[i].maximum) return 0;
    }
    for (z72_u32 i=0;i<PRE_CAPTURE_SETTINGS_COUNT;++i) {
        z72_u32 property=pre_capture_settings[i].property, value=pre_capture_settings[i].value;
        if (!pre_capture_settings_idle()) return 0;
        if (pre_capture_saved_settings[i]!=value)
            __atomic_fetch_or(&pre_capture_restore_mask,1u<<i,__ATOMIC_RELEASE);
        if (z72_photo_property(property)!=value && !z72_photo_set_property(property,value)) return 0;
    }
    return CALL(0x104d1e8bu,z72_u32,void)()==0x8019;
}

static int enable_pre_capture(void)
{
    if (!z72_shutter_input_active() ||
        WORD(CARD_SLOT)!=(z72_u32)card_dispatch ||
        !z72_card_peer_active() || !z72_photo_capture_hooks_active()) {
        return 1;
    }
    quality_select();
    if (ring_bytes || save_failures || copy_failures) return 1;
    if (!finish_input_releases() || !pre_capture_settings_idle() || !pre_capture_settings_restore())
        return 0;
    enum z72_inline_result hooks=af_sdk_install();
    if (hooks!=Z72_INLINE_READY) return hooks==Z72_INLINE_MISMATCH;
    if (!pre_capture_settings_prepare() || LOAD(enable_request)!=2) return 1;
    session_control=0; STORE(control,0); STORE(triggered,0); STORE(full_pending,0);
    STORE(stock_shutter_sound,0);
    STORE(enabled,1);
    return 1;
}

static void service_pre_capture_switch(int card_ready)
{
    z72_u32 requested=LOAD(enable_request);
    if (requested==2 && (!card_ready || !z72_card_peer_active() || !photo_view())) {
        if (!card_ready && !LOAD(enabled)) pre_capture_settings_restore();
        return;
    }
    STORE(enable_servicing,1);
    if (requested==1) {
        if (__atomic_compare_exchange_n(&enable_request,&requested,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
            STORE(enabled,0); STORE(full_pending,0); STORE(triggered,0);
            discard_review();
            if (!copy_failures && !save_failures) clean_cache();
        }
    } else if (requested==2) {
        if ((LOAD(enabled) || enable_pre_capture()) &&
            !__atomic_compare_exchange_n(&enable_request,&requested,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            STORE(enabled,0);
    }
    if (!LOAD(enabled)) pre_capture_settings_restore();
    STORE(enable_servicing,0);
}

__attribute__((noinline)) static void worker_step(void)
{
    if (LOAD(task_result)) return;
    int card_ready=pre_capture_preferred_card_ready();
    z72_u32 now=tick();
    jpeg_start_poll();
    if (__atomic_exchange_n(&triggered,0,__ATOMIC_ACQ_REL)) {
        STORE(full_pending,1);
        cycle_card_count=0;
    }
    ring_maintain();
    if (LOAD(in_flight)) {
        if (!card_stream_drain(now)) return;
        card_queue_cancel_review();
        STORE(stream.phase,0);
        STORE(file_done,1);
        STORE(in_flight,0);
        if (io_result || copy_failures) {
            clean_cache();
            card_queue_cancel_expired();
            cycle_card_count=body_queue_saved_groups();
            STORE(cycle_done,2);
            STORE(enabled,0);
            STORE(full_pending,0);
        } else {
            complete_card_shot();
        }
    }
    if (!LOAD(enabled)) {
        if (!card_ready || LOAD(enable_request)!=2) af_sdk_restore();
        finish_image_notice();
        if (card_unmounted && LOAD(control) && !LOAD(cycle_done)) {
            /* A failed submission can leave a generation without a native
             * request to retire it. The in-flight check above has drained. */
            card_queue_cancel_review();
            cycle_card_count=0;
            STORE(cycle_done,2);
            if (!copy_failures && !save_failures) clean_cache();
        }
    }
    if (destination_phase && (!LOAD(enabled) || LOAD(cycle_done) ||
        (!LOAD(full_pending) && (!LOAD(half) || !LOAD(half_latch))))) destination_phase=3;
    restore_destination();
    if (!LOAD(enabled)) finish_input_releases();
    if (LOAD(cycle_done)) {
        if (LOAD(cycle_done)==1 && !commit_frames()) return;
        finish_image_notice();
        if (LOAD(image_pending)) return;
        STORE(cycle_done,2);
    }
    if (LOAD(cycle_done)==2) {
        if (LOAD(half) || LOAD(full_latch) || destination_phase) return;
        if (!finish_input_releases() || LOAD(half) || LOAD(full_latch)) return;
        z72_u32 frozen=LOAD(control);
        if (!__atomic_compare_exchange_n(&control,&frozen,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
        session_control=0;
        STORE(cycle_done,0);
        STORE(review_ready,cycle_card_count && !save_failures);
        if (LOAD(half) && LOAD(half_latch)) {
            z72_u32 empty=0;
            z72_u32 next=__atomic_add_fetch(&generation_sequence,8,__ATOMIC_RELAXED);
            __atomic_compare_exchange_n(&control,&empty,next,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        }
        return;
    }

    if (LOAD(enable_request) || (!LOAD(enabled) && LOAD(pre_capture_restore_mask))) {
        service_pre_capture_switch(card_ready);
        return;
    }
    if (!LOAD(enabled)) return;
    if (!LOAD(full_pending) && (!LOAD(half) || !LOAD(half_latch))) {
        clean_cache();
        finish_input_releases();
        if (!LOAD(review_ready)) discard_review();
        return;
    }
    if (capture_blocked()) {
        if (LOAD(control)) {
            cycle_card_count=0;
            STORE(cycle_done,2);
        }
        STORE(full_pending,0);
        clean_cache();
        return;
    }

    z72_u32 current=LOAD(control),normal=LOAD(full_pending);
    if (!photo_view() || (!normal && LOAD(release_pending) && !finish_input_releases())) return;
    if (!(current&~7u) || (!normal && (current&FROZEN))) return;
    if ((current&~7u)!=session_control) {
        clean_cache();
        session_control=current&~7u;
        quality_select();
        body_card_route=body_queue_route(quality_setting,&body_card_files);
        if (!body_card_route) return;
        store_plan[0]=store_plan[1]=store_plan[2]=0;
    }
    if (now-last_attempt<100u) return;
    last_attempt=now;
    if (!admission_ready() || !prepare_destination(now,0)) return;
    current=LOAD(control);
    if (!LOAD(enabled) || (!normal && ((current&FROZEN) || !LOAD(half))) || !photo_view()) return;

    frame_control=current;
    STORE(card_finished,0);
    STORE(card_tracked,0);
    STORE(card_image_count,0);
    for (z72_u32 i=0;i<CARD_RECORDS;++i) {
        STORE(card_routes[i],0);
        STORE(card_image_seen[i],0);
        STORE(card_queue_frames[i].discard,0);
        card_queue_frames[i].cached=0;
        for (z72_u32 j=0;j<5;++j) card_jobs[i][j]=0;
    }
    STORE(card_peer_inflight,0);
    STORE(card_image_next,0);
    STORE(card_queue_pre_done,0);
    STORE(card_queue_post_seen,0);
    STORE(card_queue_cancelled,0);
    STORE(stock_shutter_sound,0);
    STORE(body_card_groups,0);
    STORE(body_card_expected,0);
    STORE(gate_fault,0);
    STORE(file_done,0);
    STORE(in_flight,1);
    io_result=0;
    /* Keep the native H+ admission and continue past its initial quota. */
    z72_u32 request[5]={0,0,1,0,CARD_BURST};
    STORE(stream.units,0);
    STORE(stream.expected,0);
    STORE(stream.fault,0);
    STORE(stream.progress,tick());
    STORE(stream.stop_tick,0);
    STORE(stream.end_tick,0);
    STORE(stream.phase,1);
    z72_u32 expected_ui=CAPTURE_UI_NATIVE;
    __atomic_compare_exchange_n(&WORD(CAPTURE_UI_SLOT),&expected_ui,(z72_u32)capture_ui_event,
        0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    z72_u32 result=af_capture(request,(void *)capture_done);
    if (!result) {
        z72_u32 accepted=WORD(0xb18693a0u);
        if (!accepted || accepted>CARD_BURST) STORE(gate_fault,1);
        return;
    }
    STORE(stream.phase,0);
    STORE(stream.fault,0x10);
    STORE(enabled,0);
    STORE(full_pending,0);
    if (result==0x1du) {
        STORE(in_flight,0);
        destination_phase=3;
        restore_destination();
    }
}

static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        worker_step();
        delay(50);
    }
}
z72_u32 pre_capture_switch_on(void)
{
    z72_u32 requested=LOAD(enable_request);
    return requested ? requested==2 : LOAD(enabled);
}

static int pre_capture_review_update(void)
{
    z72_u32 active=LOAD(enabled);
    if (pre_capture_switch_on()!=jpeg_menu_status) {
        jpeg_menu_status=pre_capture_switch_on();
        pre_capture_refresh_menu();
    }
    if (!active && !LOAD(card_queue_cancelled) && !LOAD(review_kind)) return 0;
    if (!active) discard_review();
    /* Native 104e6cb4 consumes this pending review RPC before its display
     * transition. Parse through the same getter and acknowledge immediately
     * through 104bf398, so the SDK provider is never held waiting for release.
     * Defer only the display action, not the source/output/native ACK. */
    int pending=z72_photo_review_pending();
    z72_u32 cancelled=LOAD(card_queue_cancelled);
    if (!pending && !LOAD(review_ready)) return 0;
    if (pending && !hold_review()) discard_review();
    if ((hold_review() || cancelled) && pending) {
        z72_u32 value=0;
        if (z72_photo_review_read(&value)) {
            if (cancelled) discard_review();
            else { STORE(review_value,value); STORE(review_kind,1); }
            z72_photo_review_ack();
        }
    }
    if (LOAD(review_kind) && LOAD(review_ready) && !hold_review() &&
        !LOAD(half) && !LOAD(full_latch) && !LOAD(release_pending) &&
        !LOAD(in_flight) && !LOAD(ring_busy) && !LOAD(peer_active) &&
        !LOAD(image_pending) && !LOAD(pre_notice_pending) && !destination_phase &&
        !BYTE(0xb1869364u) && !BYTE(0xb1869365u) && !BYTE(0xb186936bu) &&
        !WORD(0xb18693a8u) && !WORD(0xb18693acu) && photo_view() && z72_photo_review_allowed()) {
        z72_u32 kind=__atomic_exchange_n(&review_kind,0,__ATOMIC_ACQ_REL);
        STORE(review_ready,0);

        if (kind==1) z72_photo_review_show(LOAD(review_value));
        else z72_photo_review_replay();
        return 1; /* The native display action may have switched context. */
    }
    return 0;
}

static void pre_capture_install(void)
{
    if (!z72_shutter_input_install()) return;
    const unsigned char *original=CALL(0x103d3dffu,const unsigned char *,z72_u32)(0x10005);
    z72_u32 address=(z72_u32)original;
    if (!pre_capture_ram(address,28) && (address<0x10020000u || address>0x12497b78u-28 || (address&3u))) {
        return;
    }
    for (z72_u32 i=0;i<28;++i) task_descriptor[i]=original[i];
    task_descriptor[0]=1; *(z72_u32 *)(task_descriptor+8)=16384;
    *(unsigned short *)(task_descriptor+26)=0;
    CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task_control,worker,task_descriptor);
    if ((int)task_control[0]<=0) return;
    __asm__ volatile("dmb sy" ::: "memory");
    WORD(CARD_SLOT)=(z72_u32)card_dispatch;
    WORD(STREAM_SLOT)=(z72_u32)stream_event;
    STORE(task_result,CALL(0x103606dfu,z72_u32,void *)(task_control));
}

int pre_capture_can_enable(void)
{
    return LOAD(enabled) || (!LOAD(task_result) && !LOAD(in_flight) &&
        !z72_photo_capture_owned(&z72_pre_capture));
}

void pre_capture_request_switch(int on)
{
    if (on) {
        if (!LOAD(enabled)) STORE(enable_request,2);
    } else {
        STORE(enable_request,1);
        STORE(enabled,0); STORE(triggered,0); STORE(full_pending,0);
    }
}

int pre_capture_config_busy(void)
{
    return LOAD(in_flight) || LOAD(half_latch) || LOAD(full_pending) || LOAD(cycle_done);
}

void pre_capture_apply_options(z72_u32 options)
{
    STORE(duration_index,options&3u);
    STORE(jpeg_start_mode,(options>>2)&3u);
    STORE(pre_capture_type,pre_capture_option_type(options));
}

static int pre_capture_owns_photo(void)
{
    return LOAD(enabled) || LOAD(enable_request) || LOAD(enable_servicing) ||
           LOAD(pre_capture_restore_mask) || LOAD(control) || LOAD(in_flight) ||
           LOAD(cycle_done) || LOAD(release_pending);
}

static int pre_capture_ready(void)
{
    return WORD(STREAM_SLOT)==STREAM_NATIVE && z72_shutter_input_ready() &&
        WORD(CARD_SLOT)==CARD_NATIVE && af_sdk_ready();
}

static const struct z72_photo_capture_events pre_capture_events={
    .notices={[Z72_PHOTO_FILE_NOTICE]={before_file_notice,after_file_notice}},
    .defer_image=defer_image,.defer_review=defer_review
};

static z72_u32 status_icon_id;

static void bind_status_icon(z72_u32 first_label,z72_u32 first_icon)
{
    (void)first_label;
    status_icon_id=first_icon;
}

static z72_u32 status_icon(void)
{
    if (!LOAD(enabled)) return 0;
    z72_u32 session=LOAD(control);
    int buffering=(session&~7u) && !(session&(FROZEN|CANCELLED_GENERATION)) &&
        LOAD(half) && LOAD(half_latch) && LOAD(stream.phase)==1 && LOAD(stream.units) &&
        !LOAD(stream.fault) && !LOAD(gate_fault);
    return status_icon_id+buffering;
}

static const struct z72_icon_resource status_images[]={
    {0,sizeof(status_pre),{0,0},status_pre},
    {0,sizeof(status_pre_active),{0,0},status_pre_active},
};
static const struct z72_menu_resources status_resources={
    .icons=sizeof(status_images)/sizeof(*status_images),.images=status_images,.bind=bind_status_icon
};

static void register_services(struct z72_services *services)
{
    services->pre_capture_on=pre_capture_switch_on;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_pre_capture={
    .register_services=register_services,
    .setup=&z72_pre_capture_menu,.settings_profiles=pre_capture_profiles,.reset_custom=pre_capture_reset_custom,
    .prepare_hooks=pre_capture_ready,.install_hooks=pre_capture_install,
    .filter_shutter=pre_capture_shutter,.owns_photo_capture=pre_capture_owns_photo,
    .owns_photo_sound=pre_capture_owns_photo_sound,
    .show_capture_review=pre_capture_review_update,.photo_events=&pre_capture_events,
    .route_card_peer=card_peer_dispatch,
    .resources=&status_resources,.photo_status_icon=status_icon
};
