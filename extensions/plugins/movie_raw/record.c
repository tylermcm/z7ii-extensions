/* SPDX-License-Identifier: MIT */
#include "raw.h"
#include "movie_capture.h"
#define Z72_RAW_MOVIE_RECORDER 1
#define Z72_RAW_AUTO_25P 1
#define Z72_RAW_NEF_60S 1
#define Z72_RAW_NEF_BURST_LIMIT 250u
#define Z72_RAW_NEF_SLOT_BYTES (10u<<20)
#define Z72_RAW_NEF_TOKEN_RECHECK 1
#define Z72_RAW_PCM_AUTO_RATE 1
#define Z72_RAW_PCM_HD_HIGH_RATE 1
#define Z72_RAW_PCM_PREROLL_MS 94u
#define Z72_RAW_PREVIEW_PRIORITY 30u
#define Z72_RAW_UHD_23976 1
#define Z72_RAW_UHD_2997 1
#include "menu.h"
#include "movie_raw_source.h"
#include "movie_raw_dma.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

/* Two bits per menu selection, in display order. */
enum { RAW_MENU_DEFAULTS=1u|(1u<<2)|(2u<<6) };
static u32 raw_settings=RAW_MENU_DEFAULTS;
static u32 raw_split_choice;
enum { RAW_TIMEOUT_BLACK,RAW_TIMEOUT_PREVIOUS,RAW_TIMEOUT_STOP };
static u32 raw_timeout_choice=RAW_TIMEOUT_PREVIOUS,clip_timeout_choice;
enum { RAW_COMPRESSION_MIXED,RAW_COMPRESSION_ALL,RAW_COMPRESSION_OFF };
static u32 raw_compression_choice=RAW_COMPRESSION_ALL;
enum { RAW_MOV_SYNC_ON,RAW_MOV_SYNC_OFF };
static u32 raw_mov_sync_choice=RAW_MOV_SYNC_ON;
#define RECORD_ONLY() (!(load(&raw_settings)&1u) && (load(&raw_settings)&16u))
#define ARM_LABEL (RECORD_ONLY() ? "ZRV only: arm" : "MOV + ZRV: arm")
#define OPENING_LABEL (RECORD_ONLY() ? "ZRV only: opening" : "MOV + ZRV: opening")
#define ARMED_LABEL (RECORD_ONLY() ? "ZRV only: armed" : "MOV + ZRV: armed")
#define RECORD_CHUNK 0x40000u
#define RECORD_PATH "A:\\Z72DZ000.ZRV"
#define OPEN_FAILED_LABEL "RAW record: CFB open failed"
/* Direct filesystem calls accept a whole frame without a staging slot. */
#define FILE_WRITE_CHUNK (64u+5744u*2158u)
#define FILE_WRITE_ENTRY 0x105bee53u

enum {
    IDLE, OPENING, ARMED, FINISHED,
    WAIT_PROFILE,
    LINEAR_WIDTH=640, LINEAR_HEIGHT=360, LINEAR_X=712, LINEAR_Y=402, LINEAR_STRIDE=960,
    WIDTH=RAW_WIDTH, HEIGHT=RAW_HEIGHT, CROP_X=0, CROP_Y=0, STRIDE=RAW_STRIDE, SOURCE_STRIDE=RAW_STRIDE,
    FRAME_STEP=1, FRAME_LIMIT=750, FORMAT_VERSION=2,
    QUEUE_SIZE=3, CODE_BITS=12, CFA=0x02010100u,
    PIXEL_BYTES=STRIDE*HEIGHT, PACKET_BYTES=64+PIXEL_BYTES,
    FIRST_BYTE=CROP_Y*RAW_STRIDE+CROP_X*3/2,
    COPY_ROWS=16, CHUNK=RECORD_CHUNK,
    BLACK_LEVEL=252, BLACK_LEVEL_DARK_REFERENCE=1,
    MOVIE_PHASE=0xb1811788u, RECORDER_PHASE=0xb181176cu,
    MOVIE_PROGRESS_MS=0xb1f58f44u, START_DELAY_MS=2000u,
    MEDIA_TABLE_SLOT=0xb18105bcu, MEDIA_TABLE_AB=0x108abb28u,
    STOP_TAIL_MS=120, SOURCE_IDLE_MS=1000,
    FILE_OK=0x043a0080u, FILE_MISSING=0x043a0084u
};
_Static_assert(PACKET_BYTES<=FILE_WRITE_CHUNK,"Full-rate RAW uses one write request per frame");
/* The native row copy at 0x10360F44 uses aligned LDM and STM. */
_Static_assert(((FIRST_BYTE|SOURCE_STRIDE|STRIDE|PACKET_BYTES)&3u)==0,
               "Native RAW row copy requires word-aligned addresses");
enum {
    COMPLETE=1, USER_STOP, SEQUENCE_GAP, COPY_FAILED, QUEUE_FULL, WRITE_FAILED,
    NATIVE_STOP, SOURCE_STALLED
};

struct packet {
    _Alignas(64)
    u32 magic;
    u32 header_bytes, payload_bytes, ordinal, address, start_tick, copy_ms, tail_token;
    u32 reserved[8];
    unsigned char pixels[];
};
enum { MIXED_NEF=1u,MIXED_RAW12=2u };
enum { MIXED_VERSION=12u,MIXED_DROPPED=3u };
_Static_assert(__builtin_offsetof(struct packet,reserved[7])==60u,"ZRV11 frame encoding offset");
_Static_assert(__builtin_offsetof(struct packet,pixels)==64,"ZRV packet header size");
_Static_assert(sizeof(struct packet)%64u==0,"RAW heap packets must occupy whole cache lines");
static void *frame_owners[QUEUE_SIZE];
static struct packet *frame_slots[QUEUE_SIZE];
static u32 frame_capacity;
static _Alignas(64) u32 header[]={
    0x3153525au, FORMAT_VERSION, Z72_TARGET, 64, WIDTH, HEIGHT, STRIDE, CODE_BITS,
    25, FRAME_STEP, CFA, RAW_WIDTH, RAW_HEIGHT, CROP_X, CROP_Y, FRAME_LIMIT
};
struct write_sample { u32 start_tick, elapsed_ms, queued; };
static _Alignas(64) struct write_sample writes[FRAME_LIMIT];
_Static_assert(Z72_RAW_NEF_BURST_LIMIT<=FRAME_LIMIT,"UHD frame count exceeds write timing capacity");
static _Alignas(64) u32 timing_header[16]={
    0x4f49545au,64,sizeof(struct write_sample),0,
    2,[11]=QUEUE_SIZE,
};
static _Alignas(64) struct stream_footer {
    u32 magic, bytes, reason, produced, written, attempts, tail_count, peak_queue;
    u32 copy_result, copy_ms, ordinal, write_ms, max_write_ms, observed_token, live_index, live_address;
} footer;

struct worker_task { u32 control[8], descriptor[7]; int started; };
static struct worker_task capture_task, card_task;
static struct worker_task prefetch_task;
static int start_worker(struct worker_task *task,void (*entry)(void *),u32 core_mask);
static void *prefetched_owner;
static u32 prefetched_address;
#define STAGED_NEF_LIVE 0
static u32 state, stop_requested, card_error, produced, consumed, tail_token;
static u32 nef_previous_tail;
static u32 last_attempt, last_ordinal, last_frame_tick, next_file;
static int movie_started;
/* Nonzero while the driver may still be writing a frame buffer. */
static u32 dma_pending_channel;
static int file=-1;
static unsigned long long file_bytes;

static u32 load(const u32 *word) { return __atomic_load_n(word,__ATOMIC_ACQUIRE); }
static void publish(u32 *word,u32 value) { __atomic_store_n(word,value,__ATOMIC_RELEASE); }
static int movie_selected(void) { return WORD(RAW_SHOOTING_MODE)==1u; }

/* C 1.70 movie properties, before the encoder publishes a frame rate.
 * FX only. Rates 0..6 are 120, 100, 60, 50, 30, 25 and 24p. */
static int raw_format_supported(void)
{
    u32 (*setting)(u32)=(void *)0x1063c7d5u;
    if (setting(0xc3du)!=4u || setting(0xc03u)) return 0;
    const u32 size=setting(0xc01u),rate=setting(0xc02u);
    return rate<=6u && ((size==1u && rate>=2u) || (size==2u && rate>=4u));
}

static int raw_start_ready(u32 progress)
{
    if (progress>=START_DELAY_MS) return 1;
    const u32 settings=load(&raw_settings);
    return progress && (settings&0x15u)==4u && (settings>>6)!=1u &&
           BYTE(CAPTURE_TYPE)==z72_uhd.type && !WORD(PENDING_STOP) &&
           WORD(MEDIA_TABLE_SLOT)==MEDIA_TABLE_AB &&
           WORD(0xb2982160u)==1u && BYTE(0xb2982178u)==1u;
}
#define CLIP_VALUE(field,ordinary) (z72_mode->field)
#define PCM_STREAM_MODE 1
static u32 packed_uhd;
static u32 hd_nef;
#define STAGED_NEF_TEST 0
#define STAGED_NEF_INPUT (STAGED_NEF_TEST || STAGED_NEF_LIVE)
static u32 clip_pixel_bytes(void) { return z72_mode->stride*z72_mode->height; }
static u32 packet_span(void)
{
    return (64u+clip_pixel_bytes()+4095u)&~4095u;
}
static const char *prepare_error;
static int waiting_for_rec(u32 phase)
{
    return phase==WAIT_PROFILE || phase==ARMED;
}
#define HALF(a) (*(const volatile unsigned short *)(a))
enum { PRIMARY=0x20069800u, PREVIEW_CONFIG=CONFIG };
#include "movie_raw_mode_profile.h"
static u32 raw_irq(u32 a,u32 b,u32 c,u32 d);

int raw_irq_installed(void)
{
    return WORD(RAW_IRQ_SLOT)==(u32)raw_irq;
}

#include "movie_raw_diagnostics.h"
static u32 profile_busy;
static char clip_path[]=RECORD_PATH;
/* Row 0 in the recorder denotes the active option, row 1 the status / stop action. */
static void record_label(u32 row,const char *label)
{
    (void)row; (void)label;
}
/* Use the same native pose as the MOV display matrix. TIFF 8 and 6
 * rotate the stored raster counterclockwise and clockwise respectively. */
static u32 raw_clip_orientation;

static u32 raw_latch_orientation(void)
{
    u32 orientation=load(&raw_clip_orientation);
    if (orientation) return orientation;
    static const u32 tags[]={1,8,6,3};
    const u32 pose=CALL(0x103d4097u,u32,void)();
    const u32 next=pose<4u ? tags[pose] : tags[0];
    return __atomic_compare_exchange_n(&raw_clip_orientation,&orientation,next,0,
                                       __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) ? next : orientation;
}
#include "movie_raw_mov_sink.h"
enum { NEF_STOPPING=14 };

static int nef_capture_stopping(void)
{
    const u32 encoder=BYTE(RECORDER_PHASE);
    return !movie_selected() || BYTE(MOVIE_PHASE)!=1u || (encoder!=1u && encoder!=2u) ||
           WORD(PENDING_STOP) || load(&stop_requested) ||
           (RECORD_ONLY() && load(&mov_sink_state)!=MOV_SINK_ACTIVE);
}
static u32 tick(void) { return CALL(0x1062e59du,u32,void)(); }

static int recording_standby(void)
{
    return 0;
}

static struct packet *queued_packet(u32 index)
{
    u32 slot=frame_capacity==3u ? index%3u : frame_capacity==2u ? index%2u : 0u;
    return frame_slots[slot];
}

enum { WRITE_ALIGNMENT=4096 };
/* Keep the producer's writable metadata on separate cache lines. Place the
 * serialized packet at the same page offset it occupies in the ZRV file. */
static unsigned char *stream_packet(struct packet *packet,u32 index)
{
    const u32 offset=packet->reserved[5];
    (void)index;
    return (unsigned char *)packet+WRITE_ALIGNMENT+(offset&(WRITE_ALIGNMENT-1u));
}

static unsigned char *packet_pixels(struct packet *packet)
{
    if (z72_mode==&z72_uhd) return stream_packet(packet,load(&produced))+64u;
    return packet->pixels;
}

#define REFERENCE_VALUE(ordinary,linear) (ordinary)
#include "movie_raw_mov_sync.h"
#include "movie_raw_hd_live.h"

static u32 raw_irq(u32 a,u32 b,u32 c,u32 d)
{
    const u32 phase=load(&state);
    if (!movie_selected() || (phase==ARMED && z72_mode==&z72_uhd && nef_capture_stopping()))
        return CALL(RAW_IRQ_NATIVE,u32,u32,u32,u32,u32)(a,b,c,d);
    const int tracking=phase==ARMED && load(&mov_sync.enabled);
    if (tracking) publish(&mov_sync.irq,1);
    if (waiting_for_rec(phase) && (WORD(RAW_IRQ)&WORD(RAW_MASK)&0x40u)) {
        if (!__atomic_exchange_n(&profile_busy,1u,__ATOMIC_ACQUIRE)) {
            if (waiting_for_rec(load(&state))) record_tail(WORD(RAW_IRQ),WORD(RAW_IRQ+0x20u),WORD(RAW_MASK));
            publish(&profile_busy,0);
        }
        if (phase==ARMED)
        {
            const u32 previous=load(&tail_token);
            const u32 next=z72_raw_next_tail(previous,z72_raw_completed_slot());
            if (hd_live_capture())
                __atomic_store_n(&hd_tails[(next>>RAW_TOKEN_SHIFT)%RAW_SLOT_COUNT],
                    ((unsigned long long)next<<32)|tick(),__ATOMIC_RELEASE);
            if (tracking) publish(&mov_sync.tails[(next>>RAW_TOKEN_SHIFT)%SYNC_SLOTS],next);
            if (z72_mode==&z72_uhd) publish(&nef_previous_tail,previous);
            publish(&tail_token,next);
        }
    }
    const u32 result=CALL(RAW_IRQ_NATIVE,u32,u32,u32,u32,u32)(a,b,c,d);
    if (tracking) publish(&mov_sync.irq,0);
    return result;
}

static int sample_matches(const unsigned char *pixels,u32 source,u32 row)
{
    const u32 stride=CLIP_VALUE(stride,REFERENCE_VALUE(STRIDE,LINEAR_STRIDE));
    const u32 addr=source+row*CLIP_VALUE(stride,REFERENCE_VALUE(SOURCE_STRIDE,3120u))+stride-64u;
    const unsigned char *copy=pixels+row*stride+stride-64u;
    CALL(0x1034fa29u,u32,u32,u32)(addr,64);
    CALL(0x1034fa29u,u32,u32,u32)((u32)copy,64);
    for (u32 i=0;i<64u;++i)
        if (copy[i]!=BYTE(addr+i)) return 0;
    return 1;
}

static void invalidate_dma_pixels(u32 address,u32 bytes)
{
    while (bytes) {
        const u32 chunk=bytes<CHUNK ? bytes : CHUNK;
        CALL(0x1034fa29u,u32,u32,u32)(address,chunk);
        address+=chunk;
        bytes-=chunk;
    }
}
/* Only the capture worker waits on or releases its channels. Publish the
 * remaining mask after recording completion, so the writer can drain safely. */
static u32 dma_start_tick;
static u32 wait_frame_dma(u32 start,u32 budget)
{
    u32 pending=load(&dma_pending_channel),result=RAW_COPY_OK;
    for (u32 i=0;i<RAW_DMA_CHANNELS;++i) {
        if (!(pending&(1u<<i))) continue;
        u32 elapsed=tick()-start;
        u32 event=z72_raw_dma_wait(i,elapsed<budget ? budget-elapsed : 0);
        if (event==RAW_DMA_PENDING) continue;
        pending&=~(1u<<i);
        if (event!=RAW_DMA_DONE) result=RAW_DMA_ERROR;
    }
    if (!pending) log.completion_ms=tick()-dma_start_tick;
    publish(&dma_pending_channel,pending);
    return pending ? RAW_COPY_TIMEOUT : result;
}

static u32 transfer_frame(u32 first,u32 dest,u32 source,u32 bytes,u32 start)
{
    u32 second=RAW_DMA_CHANNELS,first_bytes=bytes;
    if (z72_mode==&z72_uhd) second=z72_raw_dma_acquire();
    if (tick()-start>=RAW_COPY_MS) {
        if (second!=RAW_DMA_CHANNELS) z72_raw_dma_release(second);
        z72_raw_dma_release(first);
        return RAW_COPY_TIMEOUT;
    }
    u32 mask=1u<<first;
    if (second!=RAW_DMA_CHANNELS) {
        first_bytes=(bytes/2u)&~63u;
        mask|=1u<<second;
        ++log.split_transfers;
    } else ++log.single_transfers;
    log.last_channels=mask;
    log.late_channels=0;
    log.completion_ms=0;
    dma_start_tick=tick();
    publish(&dma_pending_channel,mask);
    z72_raw_dma_start(first,dest,source,first_bytes);
    if (second!=RAW_DMA_CHANNELS)
        z72_raw_dma_start(second,dest+first_bytes,source+first_bytes,bytes-first_bytes);
    u32 result=wait_frame_dma(start,RAW_COPY_MS);
    log.late_channels=load(&dma_pending_channel);
    return result;
}
static u32 stream_copy_status(u32 token,u32 start,struct z72_raw_status *status,int *can_recheck)
{
    const u32 result=z72_raw_copy_status(&tail_token,token,start,status);
    if (result!=RAW_UNSAFE_SLOT || !*can_recheck || status->observed_token!=token) return result;

    /* Only resample a possible transition between the two safe live slots. */
    const u32 anchor=(token&RAW_TOKEN_SLOT)-1u, next=(anchor+1u)%RAW_SLOT_COUNT;
    if ((status->live_index!=anchor && status->live_index!=next) ||
        (status->live_address!=z72_raw_slot_address(anchor) &&
         status->live_address!=z72_raw_slot_address(next))) return result;

    *can_recheck=0;
    ++timing_header[13];
    CALL(0x103dc539u,void,u32)(1);
    const u32 again=z72_raw_copy_status(&tail_token,token,start,status);
    if (again==RAW_COPY_OK) ++timing_header[14];
    return again;
}
#define LEGACY_COPY_STATUS() stream_copy_status(token,packet->start_tick,status,&can_recheck)
#define COPY_STATUS() (hd_live_capture() ? hd_copy_status(token,status) : LEGACY_COPY_STATUS())
#include "movie_raw_raster_copy.h"
static void clean_bytes(const void *data,u32 bytes);
#include "movie_raw_nef_stream.h"
/* A completed copy may reach the bank just before the source. Require
 * one observed, adjacent IRQ and a stable in-bank cursor for that case. */
static int completed_raster_boundary(u32 result,u32 token,const struct z72_raw_status *status)
{
    return result==RAW_UNSAFE_SLOT && (token&RAW_TOKEN_PAIR) &&
           status->observed_token==z72_raw_next_tail(token,(token&RAW_TOKEN_SLOT)%RAW_SLOT_COUNT+1u) &&
           load(&nef_previous_tail)==token && nef_before_wrap(token,status);
}

static u32 check_raster_copy(const struct packet *packet,u32 token,struct z72_raw_status *status)
{
    const u32 result=z72_raw_copy_status(&tail_token,token,packet->start_tick,status);
    log.raster_boundary.raw_result=result;
    log.raster_boundary.cursor=status->live_tail;
    return result;
}

static u32 verify_packed_raster(const struct packet *packet,u32 token,struct z72_raw_status *status,
                              const unsigned char *pixels)
{
    const u32 before=check_raster_copy(packet,token,status);
    if (before!=RAW_COPY_OK && !completed_raster_boundary(before,token,status)) return before;
    const u32 height=z72_mode->height,source=packet->address;
    if (!sample_matches(pixels,source,0) || !sample_matches(pixels,source,height/2u) ||
        !sample_matches(pixels,source,height-1u)) return RAW_SAMPLE_CHANGED;
    const u32 after=check_raster_copy(packet,token,status);
    if (after==RAW_COPY_OK) return before==RAW_COPY_OK ? RAW_COPY_OK : RAW_UNSAFE_SLOT;
    if (!completed_raster_boundary(after,token,status)) return after;
    ++log.raster_boundary.accepted;
    return RAW_COPY_OK;
}
#include "movie_raw_prefetch.h"
enum { PREFETCH_AWAIT_REAL_TAIL=0x101u };

static void reserve_prefetch_buffer(void)
{
    const u32 id=WORD(0xb1f7cbacu),bytes=clip_pixel_bytes();
    u32 info[4];
    const u32 used=64u+bytes,span=(used+WRITE_ALIGNMENT-1u)&~(WRITE_ALIGNMENT-1u);
    const u32 request=span+WRITE_ALIGNMENT-1u;
    if ((int)id<=0 || CALL(0x10104788u,int,u32,u32 *)(id,info) || info[1] ||
        info[3]<request || info[2]<request+0x80000u) return;
    void *owner=CALL(0x1034fe31u,void *,u32,u32)(request,0u);
    if (!owner) return;
    const u32 page=((u32)owner+WRITE_ALIGNMENT-1u)&~(WRITE_ALIGNMENT-1u),addr=page+64u;
    if (!z72_raw_identity_span(page,span) || !start_worker(&prefetch_task,prefetch_worker,1u)) {
        CALL(0x1034fe7fu,void,void *)(owner);
        return;
    }
    invalidate_dma_pixels(addr,bytes);
    /* The raster overwrites only its exact pixel span. This includes the
     * padding in the final partial cache line before the first transfer. */
    CALL(0x10361035u,void,void *,u32)((void *)(page+used),span-used);
    clean_bytes((void *)(page+used),span-used);
    prefetched_owner=owner;
    publish(&prefetched_address,addr);
    prefetch_start();
}
static int take_mixed_frame(struct packet *packet,u32 token,struct z72_raw_status *status)
{
    u32 started;
    struct z72_raw_status copy_status;
    if (!prefetch_take_packed(token,&copy_status,&started)) return 0;
    const u32 seen=load(&tail_token);
    if (load(&card_error) || ((seen>>RAW_TOKEN_SHIFT)==(token>>RAW_TOKEN_SHIFT) && seen!=token)) {
        prefetch_release_packed(packet->ordinal);
        return 0;
    }
    packet->reserved[3]=packet->reserved[4]=packet->reserved[5]=0;
    packet->reserved[7]=MIXED_RAW12;
    packet->payload_bytes=clip_pixel_bytes();
    packet->start_tick=started;
    *status=copy_status;
    prefetch_accept(packet->ordinal);
    return 1;
}
static u32 encode_with_backup(struct packet *packet,u32 token,struct z72_raw_status *status)
{
    if (!load(&prefetch_enabled)) return nef_encode(packet,token,status,packet->address);

    const u32 ordinal=packet->ordinal,anchor=token>>RAW_TOKEN_SHIFT;
    const u32 actual=load(&tail_token);
    const int stopping=nef_capture_stopping();
    if (!stopping && (actual>>RAW_TOKEN_SHIFT)<anchor) return PREFETCH_AWAIT_REAL_TAIL;
    const int same_tail=(actual>>RAW_TOKEN_SHIFT)!=anchor || actual==token;
    if (header[1]==MIXED_VERSION && same_tail) {
        if (take_mixed_frame(packet,token,status)) return RAW_COPY_OK;
        if (load(&card_error)) return NEF_OUTPUT_BUSY;
    }
    const int racing=!stopping && same_tail && prefetch_ready_token(ordinal)==token;
    if (racing) ++log.backup.racing;
    u32 result=stopping ? NEF_STOPPING : nef_encode(packet,token,status,packet->address);
    if (result==RAW_COPY_OK) {
        prefetch_accept(ordinal);
        if (racing) ++log.backup.live_saved;
        return result;
    }

    prefetch_reject(ordinal);
    if (!same_tail || !nef_backup_reason(result) || load(&nef_pending) || load(&card_error)) return result;
    if (header[1]==MIXED_VERSION) return take_mixed_frame(packet,token,status) ? RAW_COPY_OK : result;
    u32 copy_token,started;
    struct z72_raw_status copy_status;
    const u32 source=prefetch_take(ordinal,&copy_status,&copy_token,&started);
    if (!source) return result;
    const u32 observed=load(&tail_token);
    if (!load(&card_error) && copy_token==token && ((observed>>RAW_TOKEN_SHIFT)!=anchor || observed==token)) {
        ++log.backup.retries;
        log.backup.last_ordinal=ordinal;
        log.backup.last_reason=result;
        *status=copy_status;
        packet->start_tick=started;
        result=nef_encode(packet,copy_token,status,source);
    }
    prefetch_release();
    if (result==RAW_COPY_OK) {
        ++log.backup.recovered;
        prefetch_accept(ordinal);
    }
    return result;
}

static u32 copy_crop(struct packet *packet,u32 token,struct z72_raw_status *status)
{
    if (hd_nef) {
        const u32 result=nef_encode(packet,token,status,packet->address);
        log.nef.last_error_ordinal=result==RAW_COPY_OK ? 0 : packet->ordinal;
        log.nef.last_error_result=result==RAW_COPY_OK ? 0 : result;
        if (result==RAW_COPY_OK) {
            log.nef.last_error_stage=0;
            packet->reserved[7]=MIXED_NEF;
            return result;
        }
        if (log.compression.choice!=RAW_COMPRESSION_MIXED ||
            (result!=NEF_UNAVAILABLE && result!=NEF_OVERSIZE)) return result;
        packet->reserved[3]=packet->reserved[4]=0;
    }
    if (z72_mode==&z72_uhd && !packed_uhd) {
        const u32 result=encode_with_backup(packet,token,status);
        if (result==RAW_COPY_OK && header[1]==MIXED_VERSION && packet->reserved[7]!=MIXED_RAW12)
            packet->reserved[7]=MIXED_NEF;
        log.nef.last_error_ordinal=result==RAW_COPY_OK ? 0 : packet->ordinal;
        log.nef.last_error_result=result==RAW_COPY_OK ? 0 : result;
        if (result==RAW_COPY_OK) log.nef.last_error_stage=0;
        return result;
    }
    const u32 source=packet->address+REFERENCE_VALUE(FIRST_BYTE,LINEAR_Y*3120u+LINEAR_X*3u/2u);
    const u32 height=CLIP_VALUE(height,REFERENCE_VALUE(HEIGHT,LINEAR_HEIGHT));
    int can_recheck=1;
    const u32 dest=(u32)packet_pixels(packet);
    const u32 bytes=clip_pixel_bytes();
    if (!z72_raw_identity_span(source,bytes) || !z72_raw_identity_span(dest,bytes))
        return RAW_SOURCE_MAPPING;
    const u32 initial=COPY_STATUS();
    if (initial!=RAW_COPY_OK) return initial;
    if (z72_mode==&z72_uhd
        || hd_live_capture()
    ) {
        const u32 stride=z72_mode->stride;
        const int sliced=BYTE(RASTER_MODE)==1;
        /* Same 256 KiB scheduling boundary as Nikon's 0x1038A112. */
        const u32 band=sliced ? (
            hd_live_capture() ? 0x40000u/RAW_STRIDE :
            0x40000u/5744u) : height;
        packet->reserved[3]=0;
        for (u32 row=0;row<height;row+=band) {
            u32 rows=height-row<band ? height-row : band;
            u32 result=raster_copy_rows(dest+row*stride,source+row*stride,stride,rows,
                                        packet->start_tick,sliced);
            if (!row && result==RAW_DMA_BUSY && hd_live_capture()) goto transfer_linear;
            if (result!=RAW_COPY_OK) return result;
            if (packed_uhd && row+rows==height)
                return verify_packed_raster(packet,token,status,(const unsigned char *)dest);
            result=COPY_STATUS();
            if (result!=RAW_COPY_OK) return result;
        }
        goto verify_samples;
    }
transfer_linear:;
    u32 channel=z72_raw_dma_acquire();
    /* The stock allocator yields for one tick before scanning again. Limit
     * the wait within this frame and retain the original copy deadline. */
    while (channel==RAW_DMA_CHANNELS && tick()-packet->start_tick<8u && packet->reserved[4]<8u) {
        CALL(0x103dc539u,void,u32)(1);
        ++packet->reserved[4];
        const u32 check=COPY_STATUS();
        if (check!=RAW_COPY_OK) return check;
        if (tick()-packet->start_tick>8u) break;
        channel=z72_raw_dma_acquire();
    }
    if (channel==RAW_DMA_CHANNELS) return RAW_DMA_BUSY;
    u32 transfer=transfer_frame(channel,dest,source,bytes,packet->start_tick);
    if (transfer!=RAW_COPY_OK) return transfer;
verify_samples:;
    u32 check=COPY_STATUS();
    if (check!=RAW_COPY_OK) return check;
    const unsigned char *pixels=packet_pixels(packet);
    if (!sample_matches(pixels,source,0) || !sample_matches(pixels,source,height/2u) ||
        !sample_matches(pixels,source,height-1u)) return RAW_SAMPLE_CHANGED;
    return COPY_STATUS();
}
#undef COPY_STATUS
#undef LEGACY_COPY_STATUS

static void clean_bytes(const void *data,u32 bytes)
{
    const unsigned char *cursor=data;
    while (bytes) {
        u32 chunk=bytes<CHUNK ? bytes : CHUNK;
        CALL(0x1034f9edu,void,const void *,u32)(cursor,chunk);
        cursor+=chunk;
        bytes-=chunk;
    }
}

/* The producer alone changes the capture result and publishes FINISHED. */
static void finish(u32 reason)
{
    footer.reason=reason;
    footer.tail_count=load(&tail_token)>>RAW_TOKEN_SHIFT;
    /* Capture stop state before the writer drains the queue. */
    timing_header[5]=movie_started;
    timing_header[6]=BYTE(MOVIE_PHASE);
    timing_header[7]=BYTE(RECORDER_PHASE);
    timing_header[8]=BYTE(CAPTURE_TYPE);
    timing_header[9]=WORD(PENDING_STOP);
    timing_header[10]=load(&produced) ? tick()-last_frame_tick : 0;
    timing_header[15]=load(&mov_discarded_bytes);
    z72_movie_hook_replace(RAW_IRQ_SLOT,(u32)raw_irq,RAW_IRQ_NATIVE);
    publish(&state,FINISHED);
}

static int native_movie_ended(void)
{
    const u32 phase=BYTE(MOVIE_PHASE);
    if (phase==1u) movie_started=1;
    /* 0x1048677A moves through 1, 2, 3, 0. The ordinary encoder's
     * callback enters phase 3 at 0x1048607E when it acknowledges stop. */
    return movie_started && (phase==0u || phase==2u || phase==3u || BYTE(RECORDER_PHASE)==3u);
}

static void capture_step(void)
{
    if (STAGED_NEF_LIVE) {
        return;
    }
    if (load(&state)!=ARMED) return;
    if (load(&card_error)) { finish(WRITE_FAILED); return; }
    if (!movie_selected()) { finish(NATIVE_STOP); return; }
    /* A verified copy from this REC can outlive its sensor slot and the stop
     * IRQ. Only drain the frame immediately after the last published frame. */
    const u32 saved_anchor=load(&produced) ? prefetch_ready_token(last_ordinal+1u) : 0;
    if (load(&stop_requested) && !saved_anchor) { finish(USER_STOP); return; }

    int stopping=0;
    u32 count;
    {
        stopping=native_movie_ended();
        count=load(&produced);
        if (z72_mode==&z72_uhd && !saved_anchor && nef_capture_stopping()) { finish(NATIVE_STOP); return; }
        if (stopping && !saved_anchor) { finish(NATIVE_STOP); return; }
        const u32 sink=load(&mov_sink_state);
        if (RECORD_ONLY()) {
            if (sink==MOV_SINK_CLOSED) { finish(NATIVE_STOP); return; }
            if (sink!=MOV_SINK_ACTIVE) return;
        }
        if (!count) {
            if (stopping) { finish(NATIVE_STOP); return; }
            const u32 encoder=BYTE(RECORDER_PHASE);
            if (!movie_started || (encoder!=1u && encoder!=2u) ||
                !raw_start_ready(WORD(MOVIE_PROGRESS_MS))) return;
        }
    }
    const int recent_hd=hd_live_capture();
    /* The encoder owns a writer slot until its packet is drained. Choose a
     * live source only after a destination becomes available. */
    if (z72_mode==&z72_uhd && count-load(&consumed)>=frame_capacity) {
        /* Keep the queued frames intact. The ordinal gap will supply drop
         * markers after the writer releases a slot. */
        if (header[1]==MIXED_VERSION && clip_timeout_choice!=RAW_TIMEOUT_STOP) return;
        if (tick()-last_frame_tick>=NEF_OUTPUT_WAIT_MS) finish(QUEUE_FULL);
        return;
    }
    u32 token=load(&tail_token);
    /* Leave a gap marker, then sample the live tail again. A verified copy
     * in the private pool is independent of the sensor slot's lifetime. */
    const int use_latest=header[1]==MIXED_VERSION && clip_timeout_choice!=RAW_TIMEOUT_STOP &&
        !stopping && !load(&stop_requested);
    if (recent_hd && count
        && !use_latest
    ) token=hd_capture_token(token,last_ordinal+1u);
    int backfilled=0;
    /* If the genuine IRQ has arrived it owns the slot identity. */
    if (saved_anchor && (saved_anchor>>RAW_TOKEN_SHIFT)!=(token>>RAW_TOKEN_SHIFT)
        && (!use_latest || load(&prefetch_state)==PREFETCH_READY)
    ) token=saved_anchor;
    if (count && z72_mode==&z72_uhd && (token&RAW_TOKEN_PAIR) &&
        !use_latest &&
        (token>>RAW_TOKEN_SHIFT)==last_ordinal+NEF_FRAME_STEP+2u) {
        const u32 prior=load(&nef_previous_tail);
        if (header[1]==MIXED_VERSION && clip_timeout_choice!=RAW_TIMEOUT_STOP) {
            if (load(&tail_token)!=token) return;
            if ((prior&RAW_TOKEN_PAIR) && (prior>>RAW_TOKEN_SHIFT)==last_ordinal+NEF_FRAME_STEP+1u) {
                token=prior;
                backfilled=1;
            }
        } else
        {
            if (load(&tail_token)!=token || !(prior&RAW_TOKEN_PAIR) ||
                (prior>>RAW_TOKEN_SHIFT)!=last_ordinal+NEF_FRAME_STEP+1u) return;
            token=prior;
            backfilled=1;
        }
    }
    const int profile_lost=count && footer.copy_result==RAW_PROFILE_CHANGED;
    if (profile_lost || !(token&RAW_TOKEN_PAIR) || token==last_attempt ||
        (recent_hd && count && (token>>RAW_TOKEN_SHIFT)<=last_ordinal)
    ) {
        if (count) {
            const u32 idle=tick()-last_frame_tick;
            if (stopping && (profile_lost || idle>=STOP_TAIL_MS)) finish(NATIVE_STOP);
            else if (idle>=SOURCE_IDLE_MS) finish(profile_lost ? COPY_FAILED : SOURCE_STALLED);
        }
        return;
    }
    last_attempt=token;
    const u32 source_ordinal=(token>>RAW_TOKEN_SHIFT)-(recent_hd ? 0u : 1u);
    u32 ordinal=source_ordinal;
    const u32 step=z72_mode==&z72_uhd ? NEF_FRAME_STEP : FRAME_STEP;
    if (count && ordinal-last_ordinal<step) return;
    const int resumable=header[1]==MIXED_VERSION && clip_timeout_choice!=RAW_TIMEOUT_STOP;
    if (resumable && count && ordinal<=last_ordinal) return;
    const u32 skipped=resumable && count ? ordinal-last_ordinal-1u : 0u;
    if (skipped) ordinal=last_ordinal+1u;
    u32 backlog=count-load(&consumed);
    footer.ordinal=ordinal;
    if (count && ordinal!=last_ordinal+step) { finish(SEQUENCE_GAP); return; }
    const u32 capacity=frame_capacity;
    const int scratch_only=z72_mode==&z72_uhd && backlog==capacity;
    struct packet scratch_header;
    if (backlog==capacity) {
        if (!scratch_only)
        {
            if (resumable && (recent_hd
                || z72_mode==&z72_hd
            )) { last_attempt=0; return; }
            finish(QUEUE_FULL); return;
        }
    }

    struct packet *packet=queued_packet(count);
    if (scratch_only) packet=&scratch_header;
    CALL(0x10361035u,void,void *,u32)(packet,64);
    packet->magic=0x3152465au; /* ZFR1 */
    packet->header_bytes=64;
    packet->payload_bytes=REFERENCE_VALUE(clip_pixel_bytes(),LINEAR_STRIDE*LINEAR_HEIGHT);
    packet->ordinal=ordinal;
    const u32 bank=(token&RAW_TOKEN_SLOT)+RAW_SLOT_COUNT-2u+(u32)recent_hd;
    packet->address=z72_raw_slot_address((bank+RAW_SLOT_COUNT-skipped%RAW_SLOT_COUNT)%RAW_SLOT_COUNT);
    packet->start_tick=tick();
    packet->reserved[3]=0x3152425au; /* ZBR1: DMA channel retry waits */
    if (!recording_standby()) {
        packet->reserved[0]=0x314c425au; /* ZBL1 */
        packet->reserved[1]=BLACK_LEVEL;
        packet->reserved[2]=BLACK_LEVEL_DARK_REFERENCE;
    }
    struct z72_raw_status status;
    CALL(0x10361035u,void,void *,u32)(&status,sizeof(status));
    ++footer.attempts;
    /* A slot-less marker leaves a frame interval available for PCM and export. */
    const int dma_source=packed_uhd || recent_hd
        || z72_mode==&z72_hd
        ;
    footer.copy_result=skipped ? RAW_WINDOW_EXPIRED : copy_crop(packet,token,&status);
    if (resumable && (count || !recent_hd) && !load(&nef_pending) && !load(&card_error) && !nef_capture_stopping() &&
        (!dma_source || !load(&dma_pending_channel)) &&
        (footer.copy_result==RAW_WINDOW_EXPIRED || footer.copy_result==RAW_UNSAFE_SLOT ||
         footer.copy_result==RAW_SNAPSHOT_UNSTABLE || footer.copy_result==RAW_SAMPLE_CHANGED ||
         (dma_source && footer.copy_result==RAW_DMA_BUSY) ||
         footer.copy_result==RAW_COPY_TIMEOUT)) {
        packet->payload_bytes=0;
        packet->reserved[5]=0;
        packet->reserved[7]=MIXED_DROPPED;
        status.observed_token=load(&tail_token);
        ++log.dropped.frames;
        log.dropped.last_ordinal=ordinal;
        log.dropped.last_reason=footer.copy_result;
        prefetch_accept(ordinal);
        if (skipped) last_attempt=0;
        footer.copy_result=RAW_COPY_OK;
    }
    footer.copy_ms=packet->copy_ms=tick()-packet->start_tick;
    footer.observed_token=packet->tail_token=status.observed_token;
    footer.live_index=status.live_index;
    footer.live_address=status.live_address;
    if (footer.copy_result!=RAW_COPY_OK) {
        /* An early copy can be rejected before the actual next tail. A
         * direct encode must wait for the genuine tail in that case. */
        if (footer.copy_result==PREFETCH_AWAIT_REAL_TAIL) {
            last_attempt=0;
            return;
        }
        if ((z72_mode==&z72_uhd || hd_nef) && (footer.copy_result==NEF_STOPPING || nef_capture_stopping())) {
            finish(load(&stop_requested) ? USER_STOP : NATIVE_STOP);
            return;
        }
        if (footer.copy_result==NEF_OUTPUT_BUSY) {
            finish(load(&card_error) ? WRITE_FAILED : QUEUE_FULL);
            return;
        }
        if (load(&nef_pending) || footer.copy_result==NEF_OVERSIZE) { finish(COPY_FAILED); return; }
        if (load(&dma_pending_channel) || footer.copy_result==RAW_DMA_ERROR) { finish(COPY_FAILED); return; }
        if (count && footer.copy_result!=RAW_PROFILE_CHANGED) finish(COPY_FAILED);
        else if (!count && footer.attempts==5u) finish(COPY_FAILED);
        return;
    }
    last_ordinal=ordinal;
    last_frame_tick=packet->start_tick;
    if (backfilled) ++log.nef_terminal.backfilled;
    if (scratch_only) {
        packet=queued_packet(count);
        CALL(0x10360f44u,void,void *,const void *,u32)(packet,&scratch_header,64u);
        backlog=count-load(&consumed);
    }
    if (backlog+1u>footer.peak_queue) footer.peak_queue=backlog+1u;
    if (z72_mode==&z72_hd && packet->reserved[7]!=MIXED_DROPPED
        && packet->reserved[7]!=MIXED_NEF
        && (load(&mov_sync.enabled)
        || header[1]==MIXED_VERSION
    ))
        packet->reserved[7]=MIXED_RAW12;
    clean_bytes(packet,64);
    if (header[1]==MIXED_VERSION) {
        if (packed_uhd && packet->reserved[7]!=MIXED_DROPPED)
            packet->reserved[7]=MIXED_RAW12;
        if (packet->reserved[7]==MIXED_RAW12) ++log.mixed.packed_frames;
        else if (packet->reserved[7]==MIXED_NEF) ++log.mixed.nef_frames;
    }
    publish(&produced,count+1u);
    if (!PCM_STREAM_MODE)
    if (count+1u==CLIP_VALUE(limit,REFERENCE_VALUE(FRAME_LIMIT,LINEAR_LIMIT))) finish(COMPLETE);
}

static void capture_worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (!STAGED_NEF_LIVE && load(&nef_pending) && load(&nef_complete)
            && ((int)nef_event<=0 || nef_wait_event(0))
        ) publish(&nef_pending,0);
        const u32 pending=load(&dma_pending_channel);
        if (pending==RASTER_PENDING) {
            /* The prefetch worker owns both the DMA wait and any late reap. */
            if (!load(&prefetched_address))
                raster_reap(0);
        }
        else
        if (pending) wait_frame_dma(0,0);
        const u32 before=load(&produced);
        capture_step();
        /* A completed encode can wake after the following frame IRQ. Consume
         * that pending event now. All no-progress paths still yield. */
        if (load(&state)==ARMED && ((z72_mode==&z72_uhd && z72_clip_fps_num==30000u)
            || hd_live_capture()
            || !last_attempt /* Retry immediately after publishing a gap marker. */
            ) &&
            load(&produced)!=before
            && load(&tail_token)!=last_attempt
        ) continue;
        CALL(0x103dc539u,void,u32)(load(&state)==ARMED ? (STAGED_NEF_LIVE ? 1u : 2u) : 20u);
    }
}

static u32 file_status(const char *path)
{
    u32 object[10];
    CALL(0x10361035u,void,void *,u32)(object,sizeof(object));
    CALL(0x104d3c01u,void,u32 *,const char *)(object,path);
    u32 result=CALL(0x104d3c05u,u32,u32 *,u32,u32)(object,0,0);
    if (result==FILE_OK && CALL(0x104d3c91u,u32,u32 *)(object)!=FILE_OK) return 1;
    return result;
}

static u32 failed_roll_footer_written;

static void segment_file_error(u32 operation,u32 result)
{
    if (!log.segment_files.operation) {
        log.segment_files.operation=operation;
        log.segment_files.result=result;
    }
}

/* The ordinary service registers each handle separately (command 0x11).
 * Its matching close (0x0a) commits the directory entry and releases it. */
static u32 close_segment_file(int fd,unsigned long long length)
{
    const u32 sized=length ? CALL(0x1047102fu,u32,int,u32,u32,u32)(
        fd,0,(u32)length,(u32)(length>>32)) : 0;
    const u32 closed=CALL(0x105be9ddu,u32,int)(fd);
    if (sized) segment_file_error(4,sized);
    if (closed) segment_file_error(5,closed);
    if (!sized && !closed) ++log.segment_files.closed;
    return sized ? sized : closed;
}
static u32 next_part;
/* The stem and dot are shared by the main clip and its numbered parts. */
enum { PART_PREFIX=sizeof(clip_path)-4u, PART_PATH_BYTES=PART_PREFIX+1u+10u+1u };
#include "movie_raw_directory.h"

static void part_path(char *out,const char *base,u32 part)
{
    for (u32 i=0;i<PART_PREFIX;++i) out[i]=base[i];
    char digits[10];
    u32 count=0;
    do {
        digits[count++]=(char)('0'+part%10u);
        part/=10u;
    } while (part);
    if (count==1u) digits[count++]='0';
    out+=PART_PREFIX;
    *out++='Z';
    while (count) *out++=digits[--count];
    *out=0;
}

static int create_raw_file(const char *name)
{
    char path[RAW_PATH_BYTES];
    name=movie_raw_path(path,name);
    const int fd=CALL(0x105beb2bu,int,const char *,u32)(name,0x20u);
    if (fd<0) segment_file_error(3,(u32)fd);
    else ++log.segment_files.opened;
    return fd;
}

static int open_clip_part(void)
{
    char name[PART_PATH_BYTES];
    part_path(name,clip_path,next_part);
    const u32 status=raw_file_status(name);
    if (status!=FILE_MISSING) {
        segment_file_error(1,status);
        return -1;
    }
    const int fd=create_raw_file(name);
    if (fd>=0) ++next_part;
    return fd;
}

static int open_clip(void)
{
    char name[]=RECORD_PATH;
    name[0]=(load(&raw_settings)&4u) ? 'A' : 'B';
    clip_path[0]=name[0];
    if (!prepare_movie_directory(name[0])) return -1;
    name[7]=RECORD_ONLY() ? 'Z' : 'M';
    if (z72_mode==&z72_uhd) name[6]='N';
    for (;;++next_file) {
        if (next_file>=1000u) {
            /* Eight 8.3 basename characters, independent of previous clips. */
            u32 number=next_file;
            name[3]=RECORD_ONLY() ? 'R' : 'M';
            for (u32 i=10;i>3;--i) {
                const u32 digit=number%36u;
                name[i]=(char)(digit<10u ? '0'+digit : 'A'+digit-10u);
                number/=36u;
            }
        } else
        {
            name[8]=(char)('0'+next_file/100u);
            name[9]=(char)('0'+next_file/10u%10u);
            name[10]=(char)('0'+next_file%10u);
        }
        u32 status=raw_file_status(name);
        if (status==FILE_OK) {
            movie_stem[0]=0; /* The paired name is occupied. Use the RAW counter. */
            continue;
        }
        if (status!=FILE_MISSING) {
            segment_file_error(1,status);
            break;
        }
        for (u32 i=3;i<=10u;++i) clip_path[i]=name[i];
        char part[PART_PATH_BYTES];
        part_path(part,name,0);
        status=raw_file_status(part);
        if (status==FILE_OK) {
            movie_stem[0]=0;
            continue;
        }
        if (status!=FILE_MISSING) {
            segment_file_error(1,status);
            break;
        }
        const int fd=create_raw_file(name);
        if (fd>=0) {
            ++next_file;
            next_part=0;
        }
        return fd;
    }
    return -1;
}

static int write_bytes(const void *data,u32 bytes)
{
    const unsigned char *cursor=data;
    while (bytes) {
        const u32 chunk=bytes<FILE_WRITE_CHUNK ? bytes : FILE_WRITE_CHUNK;
        u32 actual=0;
        /* Photo open returns the filesystem handle. Use the same locked write as
         * Nikon's 0x1044B270 worker. Every block of this file uses this path. */
        const u32 status=CALL(0x1047109du,u32,int,const void *,u32,u32 *)(file,cursor,chunk,&actual);
        if (actual<=chunk) file_bytes+=actual;
        if (status || actual!=chunk)
            return 0;
        cursor+=chunk;
        bytes-=chunk;
    }
    return 1;
}
#include "movie_raw_pcm.h"
#include "movie_raw_volume_timing.h"
#include "movie_raw_nvme_admin_snapshot.h"
static int same_card_cfexpress(void)
{
    return clip_path[0]=='A' && !RECORD_ONLY() && log.route.descriptor_slot==0u && mxic_record_route_enabled();
}
static int write_hd_packet(u32 index)
{
    struct packet *packet=queued_packet(index);
    if (packet->reserved[7]!=MIXED_DROPPED) {
        const u32 span=packet_span();
        if (hd_nef) {
            /* A rejected encode may have touched this slot's packed padding. */
            const u32 used=64u+clip_pixel_bytes();
            invalidate_dma_pixels((u32)packet+used,span-used);
            CALL(0x10361035u,void,void *,u32)((unsigned char *)packet+used,span-used);
            clean_bytes((unsigned char *)packet+used,span-used);
        }
        const int saved=clip_path[0]=='A' ? write_frame_bulk((const unsigned char *)packet,span,same_card_cfexpress()) :
                        hd_live_capture() ? write_timed_bulk(packet,span,0) : write_bytes(packet,span);
        if (saved && packet->reserved[7]==MIXED_RAW12) ++log.mixed.packed_written;
        return saved;
    }
    /* The preceding frame may have retained FS_LOCK for a second write. */
    release_volume_lock();
    CALL(0x10361035u,void,void *,u32)(packet->pixels,WRITE_ALIGNMENT-64u);
    clean_bytes(packet,WRITE_ALIGNMENT);
    return write_bytes(packet,WRITE_ALIGNMENT);
}
/* The encoder already places each packet at its final file offset modulo
 * 4096. Keep the unfinished page outside its slot before releasing it. */
static struct {
    _Alignas(64) unsigned char tail[WRITE_ALIGNMENT];
    u32 enabled,pending;
} same_card_pages;

static int write_aligned_packet(u32 index)
{
    struct packet *packet=queued_packet(index);
    unsigned char *start=stream_packet(packet,index);
    const int mixed_packed=header[1]==MIXED_VERSION && packet->reserved[7]==MIXED_RAW12;
    const int mixed_dropped=header[1]==MIXED_VERSION && packet->reserved[7]==MIXED_DROPPED;
    if (mixed_dropped && packet->payload_bytes) return 0;
    if (mixed_packed) {
        if (packet->payload_bytes!=clip_pixel_bytes()) return 0;
        if (!packed_uhd) {
            const u32 pixels=prefetch_packed_address(packet->ordinal);
            if (!pixels) return 0;
            start=(unsigned char *)(pixels-64u);
        }
    } else if (header[1]==MIXED_VERSION && !mixed_dropped &&
               (packet->reserved[7]!=MIXED_NEF || packet->payload_bytes>nef_slot_payload_limit))
        return 0;
    if (!NEF_SLOT_ENCODE && nef_write_from_scratch(index,packet->payload_bytes))
        start=nef_scratch_packet(packet->reserved[5]);
    u32 bytes=64u+packet->payload_bytes;
    bytes=(bytes+63u)&~63u;
    const u32 padded=(bytes+WRITE_ALIGNMENT-1u)&~(WRITE_ALIGNMENT-1u);
    if (padded>bytes) {
        CALL(0x10361035u,void,void *,u32)(start+bytes,padded-bytes);
        clean_bytes(start+bytes,padded-bytes);
    }
    bytes=padded;
    u32 head=(-(u32)start)&(WRITE_ALIGNMENT-1u);
    u32 bulk=(bytes-head)&~(WRITE_ALIGNMENT-1u);
    u32 tail=bytes-head-bulk;
    if (same_card_pages.enabled) {
        const u32 prefix=same_card_pages.pending;
        if ((file_bytes&(WRITE_ALIGNMENT-1u)) ||
            (mixed_packed
             && !packed_uhd
             ? prefix!=0u : start!=(unsigned char *)packet+WRITE_ALIGNMENT+prefix)) {
            /* A queued packet can fail validation before the inner write.
             * Preserve the previous frame's tail and avoid recursive locking. */
            release_volume_lock();
            if (!(file_bytes&(WRITE_ALIGNMENT-1u)) && prefix) {
                clean_bytes(same_card_pages.tail,prefix);
                write_bytes(same_card_pages.tail,prefix);
            }
            return 0;
        }
        unsigned char *page=start-prefix;
        if (prefix) CALL(0x10360f44u,void,void *,const void *,u32)(page,same_card_pages.tail,prefix);
        CALL(0x10360f44u,void,void *,const void *,u32)(start,packet,64u);
        clean_bytes(page,prefix+64u);
        start=page;
        head=0;
        bulk=(prefix+bytes)&~(WRITE_ALIGNMENT-1u);
        tail=prefix+bytes-bulk;
    } else {
    if ((((u32)file_bytes^(u32)start)&(WRITE_ALIGNMENT-1u))!=0) return 0;

    /* The filesystem CPU-copies partial sectors. Discard cached edges before
     * reading DMA pixels or touching the cache line shared with the header. */
    invalidate_dma_pixels((u32)start,head>=64u ? head : 64u);
    if (tail) invalidate_dma_pixels((u32)start+head+bulk,tail);
    CALL(0x10360f44u,void,void *,const void *,u32)(start,packet,64u);
    clean_bytes(start,64u);
    }

    u32 before=tick();
    const u32 reads=log.volume.read_calls,payload_calls=log.volume.data_calls,other=log.volume.other_calls;
    const u32 writes=log.nvme.writes,write_ms=log.nvme.write_ms;
    const u32 flushes=log.nvme.flushes,flush_ms=log.nvme.flush_ms;
    const u32 bitmap_reads=log.bitmap.candidates,bitmap_hits=log.bitmap.hits;
    const u32 bitmap_batches=log.bitmap.prefetch_calls;
    if (!write_bytes(start,head)) return 0;
    u32 bulk_start=tick();
    const u32 pos_before=(u32)file_bytes;
    if (!write_frame_bulk(start+head,bulk,same_card_pages.enabled || (hd_nef && same_card_cfexpress()))) {
        const u32 actual=(u32)file_bytes-pos_before;
        if (same_card_pages.enabled && actual<same_card_pages.pending) {
            clean_bytes(same_card_pages.tail,same_card_pages.pending);
            write_bytes(same_card_pages.tail+actual,same_card_pages.pending-actual);
        }
        return 0;
    }
    u32 bulk_end=tick();
    if (same_card_pages.enabled) {
        if (tail) {
            invalidate_dma_pixels((u32)start+bulk,tail);
            CALL(0x10360f44u,void,void *,const void *,u32)(same_card_pages.tail,start+bulk,tail);
        }
        same_card_pages.pending=tail;
    } else
    if (!write_bytes(start+head+bulk,tail)) return 0;
    log.bulk_bytes+=bulk;
    if (log.bulk_bytes<bulk) ++log.nvme.bulk_bytes_high;
    log.bulk_ms+=bulk_end-bulk_start;
    u32 end=tick();
    log.edge_ms+=bulk_start-before+end-bulk_end;
    if (end-before>log.slow_write.elapsed_ms) {
        log.slow_write.ordinal=packet->ordinal;
        log.slow_write.elapsed_ms=end-before;
        log.slow_write.bulk_ms=bulk_end-bulk_start;
        log.slow_write.reads=log.volume.read_calls-reads;
        log.slow_write.payload_calls=log.volume.data_calls-payload_calls;
        log.slow_write.other_writes=log.volume.other_calls-other;
        log.slow_write.writes=log.nvme.writes-writes;
        log.slow_write.write_ms=log.nvme.write_ms-write_ms;
        log.slow_write.flushes=log.nvme.flushes-flushes;
        log.slow_write.flush_ms=log.nvme.flush_ms-flush_ms;
        log.bitmap.slow_candidates=log.bitmap.candidates-bitmap_reads;
        log.bitmap.slow_hits=log.bitmap.hits-bitmap_hits;
        log.bitmap.slow_prefetch_calls=log.bitmap.prefetch_calls-bitmap_batches;
    }
    return 1;
}
static int write_queued_uhd(u32 index)
{
    const struct packet *packet=queued_packet(index);
    const int saved=write_aligned_packet(index);
    if (header[1]==MIXED_VERSION && packet->reserved[7]==MIXED_RAW12) {
        if (saved) ++log.mixed.packed_written;
        if (!packed_uhd)
            prefetch_release_packed(packet->ordinal);
    }
    return saved;
}

static int write_queued_aligned(u32 index)
{
    if (z72_mode==&z72_uhd) return write_queued_uhd(index);
    if (hd_nef && queued_packet(index)->reserved[7]==MIXED_NEF) return write_aligned_packet(index);
    return write_hd_packet(index);
}
static void begin_clip_session(int resume)
{
    const u32 index=resume ? log.nef_segment.index+1u : 1u;
    const u32 previous=resume ? footer.reason : 0u;
    prepare_error=0;
    nef_offset=0;
    nef_scratch_until=0;
    publish(&nef_previous_tail,0);
    CALL(0x10361035u,void,void *,u32)(&footer,sizeof(footer));
    reset_profile_log();
    if (!resume && RECORD_ONLY() && (load(&raw_settings)&4u)) snapshot_nvme_admin(NVME_ADMIN_ARMED);
    log.nef_segment.index=index;
    log.nef_segment.previous_end=previous;
    if (!resume) {
    publish(&raw_clip_orientation,0);
    publish(&mov_discarded_bytes,0);
    publish(&mov_sink_state,MOV_SINK_WAITING);
    }
    file_bytes=0;
    publish(&card_error,0);
    publish(&tail_token,0);
    publish(&produced,0);
    publish(&consumed,0);
    last_attempt=0;
    last_ordinal=0;
    movie_started=resume;
    timing_header[12]=RECORD_ONLY() ? 0x314f535au : 0x3152535au; /* ZSO1 / ZSR1 */
    timing_header[13]=0;
    timing_header[14]=0;
    record_label(0,OPENING_LABEL);
    record_label(1,"RAW record: finish clip");
    publish(&state,OPENING);
}

static void begin_clip(void)
{
    begin_clip_session(0);
}

static int nef_restart_clip(void)
{
    const u32 encoder=BYTE(RECORDER_PHASE);
    if (!RECORD_ONLY() || load(&stop_requested) || BYTE(MOVIE_PHASE)!=1u ||
        (encoder!=1u && encoder!=2u) || load(&mov_sink_state)!=MOV_SINK_ACTIVE ||
        z72_mode!=&z72_uhd || !nef_owner || frame_capacity!=2u || !raw_format_supported() || !z72_raw_profile_matches()) return 0;
    if (!z72_movie_hook_replace(RAW_IRQ_SLOT,RAW_IRQ_NATIVE,(u32)raw_irq)) return 0;
    begin_clip_session(1);
    return 1;
}
static int unsupported_source(void)
{
    const struct z72_raw_mode *mode=log.source.type==z72_uhd.type ? &z72_uhd : &z72_hd;
    return log.source.num && log.source.den && log.source.width && log.source.height &&
           (log.source.type!=mode->type ||
            !z72_raw_mode_fps_num(mode,log.source.num,log.source.den) ||
            log.source.width!=mode->width || log.source.height!=mode->height);
}

static int write_report_buffer(const char *path,const void *data,u32 bytes)
{
    int fd=CALL(0x105beb2bu,int,const char *,u32)(path,0);
    if (fd<0) return 0;
    const unsigned char *cursor=data;
    while (bytes) {
        const u32 chunk=bytes<0x10000u ? bytes : 0x10000u;
        const struct { u32 kind; const void *buffer; u32 capacity; } io={1u,cursor,chunk};
        u32 actual=0;
        clean_bytes(cursor,chunk);
        if (CALL(0x105bea79u,u32,int,const void *,u32,u32 *)(fd,&io,chunk,&actual) || actual!=chunk) break;
        cursor+=chunk;
        bytes-=chunk;
    }
    const u32 close=CALL(0x105be9ddu,u32,int)(fd);
    return !close && !bytes;
}

static int save_unmatched_profile(void)
{
    char path[]="A:\\Z72FP000.LOG";
    if (!(load(&raw_settings)&4u)) path[0]='B';
    for (u32 i=0;i<1000u;++i) {
        path[8]='0'+i/100u; path[9]='0'+i/10u%10u; path[10]='0'+i%10u;
        const u32 status=file_status(path);
        if (status==FILE_MISSING) {
            return write_report_buffer(path,&log,sizeof(log));
        }
        if (status!=FILE_OK) break;
    }
    return 0;
}

static void close_clip(const char *label,int pair_next)
{
    sync_uninstall();
    mov_contention_close();
    if (file<0 && footer.reason==NATIVE_STOP && unsupported_source())
        label=save_unmatched_profile() ? "RAW: unsupported mode, see LOG" : "RAW: unsupported mode";
    if (file>=0) {
        const u32 status=close_segment_file(file,file_bytes);
        if (!status && failed_roll_footer_written) ++log.session.sealed;
        failed_roll_footer_written=0;
        if (status) {
            if (!log.session.failure) log.session.failure=7;
            label="RAW record: close failed";
            pair_next=0;
        }
        file=-1;
    }
    if (pair_next && nef_restart_clip()) return;
    /* OPENING has no producer. FINISHED has handed all packets to the writer. */
    if (prefetched_owner) {
        publish(&prefetched_address,0);
        CALL(0x1034fe7fu,void,void *)(prefetched_owner);
        prefetched_owner=0;
    }
    if (nef_owner) {
        CALL(0x1034fe7fu,void,void *)(nef_owner);
        nef_owner=0;
        nef_scratch=0;
    }
    while (frame_capacity) {
        --frame_capacity;
        if (frame_owners[frame_capacity])
            CALL(0x1034fe7fu,void,void *)(frame_owners[frame_capacity]);
        frame_slots[frame_capacity]=0;
        frame_owners[frame_capacity]=0;
    }
    (void)pair_next;
    z72_movie_hook_replace(RAW_IRQ_SLOT,(u32)raw_irq,RAW_IRQ_NATIVE);
    record_label(0,ARM_LABEL);
    if (mxic_record_disabled) label="RAW: power cycle camera";
    record_label(1,label);
    if (movie_started || log.segment_files.operation) {
        if (load(&raw_trace.source_check_ms)) raw_trace_irq_source();
        RAW_TRACE(capture_type,log.source.type);
        RAW_TRACE(fps_num,log.source.num);
        RAW_TRACE(fps_den,log.source.den);
        RAW_TRACE(width,log.source.width);
        RAW_TRACE(height,log.source.height);
        RAW_TRACE(progress_ms,log.source.progress);
        RAW_TRACE(finish_reason,footer.reason);
        RAW_TRACE(frames_written,load(&consumed));
        RAW_TRACE(file_operation,log.segment_files.operation);
        RAW_TRACE(file_result,log.segment_files.result);
        RAW_TRACE(frame_buffer_request,log.requested);
        RAW_TRACE(frame_buffers,log.allocated_slots[0]+log.allocated_slots[1]);
        RAW_TRACE(general_largest_block,log.largest_block[0]);
        RAW_TRACE(heap_largest_block,log.largest_block[1]);
        RAW_TRACE(result,label);
        RAW_TRACE(finished_request,load(&raw_trace.rec_requests));
    }
    if (raw_media_owner) {
        CALL(0x1034fe7fu,void,void *)(raw_media_owner);
        raw_media_owner=0;
        pcm_data=0;
        media_page=0;
    }
    publish(&state,IDLE);
}

static int write_timing(u32 count)
{
    if (same_card_pages.enabled && same_card_pages.pending) {
        clean_bytes(same_card_pages.tail,same_card_pages.pending);
        if (!write_bytes(same_card_pages.tail,same_card_pages.pending)) return 0;
        same_card_pages.pending=0;
    }
    timing_header[3]=count; /* ZTIO maps entries to ZFR1 blocks in file order. */
    clean_bytes(timing_header,sizeof(timing_header));
    clean_bytes(writes,count*sizeof(writes[0]));
    return write_bytes(timing_header,sizeof(timing_header)) && write_bytes(writes,count*sizeof(writes[0]));
}
#include "movie_raw_size_segments.h"
static void record_write_time(u32 row,u32 start,u32 depth)
{
    const u32 elapsed=tick()-start;
    if (PCM_STREAM_MODE) {
        segment_last_ordinal=queued_packet(row)->ordinal;
        row%=FRAME_LIMIT;
    }
    writes[row]=(struct write_sample){start,elapsed,depth};
    footer.write_ms+=elapsed;
    if (elapsed>footer.max_write_ms) footer.max_write_ms=elapsed;
}

static void writer_step(void)
{
    const u32 current=load(&state);
    if (current==IDLE) return;
    if (current==OPENING) {
        same_card_pages.enabled=same_card_pages.pending=0;
        segment_first=segment_last_ordinal=0;
        meta_done=timeline_anchor=current_partial=0;
        CALL(0x10361035u,void,void *,u32)(&pcm_clip,sizeof(pcm_clip));
        publish(&state,WAIT_PROFILE);
        record_label(0,ARMED_LABEL);
        return;
    }
    if (current==WAIT_PROFILE) {
        const int was_started=movie_started;
        const int ended=native_movie_ended();
        const u32 encoder=BYTE(RECORDER_PHASE);
        if (movie_started && !was_started) {
            RAW_TRACE(wait_stage,RAW_WAIT_ENCODER);
            RAW_TRACE(source_check_ms,0);
        }
        if (movie_started && !ended && (encoder==1u || encoder==2u)) {
            log.source.type=BYTE(CAPTURE_TYPE);
            log.source.num=WORD(0xb1f5995cu);
            log.source.den=WORD(0xb1f59960u);
            log.source.width=WORD(GEOMETRY+0x18u)>>16;
            log.source.height=WORD(GEOMETRY+0x1cu)>>16;
            log.source.stride=WORD(PREVIEW+8u);
            log.source.format=WORD(GEOMETRY+0x14u);
            log.source.progress=WORD(MOVIE_PROGRESS_MS);
        }
        if (!movie_selected() || ended || load(&stop_requested)) {
            prepare_error="RAW: stopped before source ready";
            finish(NATIVE_STOP);
            return;
        }
        const u32 admin_start=log.nvme_admin[NVME_ADMIN_STARTED].status;
        if ((!admin_start || admin_start==NVME_ADMIN_BUSY) && movie_started &&
            (encoder==1u || encoder==2u) && RECORD_ONLY() && (load(&raw_settings)&4u))
            snapshot_nvme_admin(NVME_ADMIN_STARTED);
        if (!movie_started || (encoder!=1u && encoder!=2u)) return;
        if (!raw_start_ready(WORD(MOVIE_PROGRESS_MS))) {
            RAW_TRACE(wait_stage,RAW_WAIT_PROGRESS);
            return;
        }
        if (!STAGED_NEF_INPUT && RECORD_ONLY() && load(&mov_sink_state)!=MOV_SINK_ACTIVE) {
            RAW_TRACE(wait_stage,RAW_WAIT_VIRTUAL_FILE);
            return;
        }
        z72_mode=BYTE(CAPTURE_TYPE)==z72_uhd.type ? &z72_uhd : &z72_hd;
        z72_clip_fps_num=z72_source_fps_num();
        if (nef_owner && z72_mode!=&z72_uhd) {
            prepare_error="RAW: mode changed between segments";
            finish(NATIVE_STOP);
            return;
        }
        const int profile_ok=z72_raw_profile_matches();
        if (!profile_ok || !z72_raw_slot_at_tail(z72_mode->tail_offset)) {
            RAW_TRACE(wait_stage,RAW_WAIT_SOURCE);
            raw_trace_wait_source(profile_ok,log.source.progress);
            return;
        }
        RAW_TRACE(wait_stage,RAW_PREPARE_OUTPUT);
        if (!allocate_raw_media()) {
            prepare_error="RAW: no audio and segment buffer";
            finish(WRITE_FAILED);
            return;
        }
        if (z72_mode==&z72_uhd && RECORD_ONLY() && (load(&raw_settings)&4u))
            snapshot_nvme_admin(NVME_ADMIN_PRE_FRAME);
        log.route.settings=load(&raw_settings);
        log.route.factory=CALL(0x10100491u,u32,u32)(0xc3a);
        /* 0x10457BBC builds the kind-0 descriptor under this semaphore. */
        CALL(0x10360f19u,void,u32)(0xb188abd8u);
        log.route.descriptor_valid=WORD(0xb2982160u);
        log.route.descriptor_slot=BYTE(0xb2982178u);
        CALL(0x10360f13u,void,u32)(0xb188abd8u);
        if (WORD(MOVIE_PROGRESS_MS)<START_DELAY_MS &&
            (log.route.descriptor_valid!=1u || log.route.descriptor_slot!=1u)) return;
        /* The menu remains editable in WAIT_PROFILE. Latch once per REC,
         * after the native recorder and its frame source are ready. */
        const u32 split=load(&raw_split_choice);
        file_cap=split ? 1ull<<(31u+split) : 0;
        log.recording.selection=split+1u;
        log.recording.cap_low=(u32)file_cap;
        log.recording.cap_high=(u32)(file_cap>>32);
        /* The writer and producer share the same representation for this
         * recording and all its parts. */
        const u32 compression=load(&raw_compression_choice);
        packed_uhd=z72_mode==&z72_uhd && compression==RAW_COMPRESSION_OFF;
        nef_configure_geometry(compression);
        log.compression.choice=compression;
        const u32 alignment=PCM_STREAM_MODE ? WRITE_ALIGNMENT : 64u;
        if (z72_mode==&z72_uhd
            && !nef_owner
            && !NEF_SLOT_ENCODE && !nef_allocate()) {
            prepare_error="RAW: no NEF hardware buffer";
            finish(WRITE_FAILED);
            return;
        }
        if (z72_mode==&z72_uhd && !packed_uhd) {
            if (!NEF_SLOT_ENCODE && !frame_capacity) nef_allocate_slot_pair();
            log.nef_buffers.payload_limit=nef_slot_payload_limit;
            log.nef_buffers.combined_request=nef_slot_pair_bytes;
        }
        const u32 span=packed_uhd ? WRITE_ALIGNMENT+packet_span() :
                       z72_mode==&z72_uhd || hd_nef ? nef_slot_payload_limit+64u+2u*WRITE_ALIGNMENT+NEF_SLOT_GUARD : packet_span();
        const u32 request=span+alignment-1u;
        log.requested=request;
        if (nef_owner && frame_capacity) log.allocated_slots[0]=frame_capacity;
        const u32 pool_count=
            z72_mode==&z72_uhd && !NEF_SLOT_ENCODE ? 1u :
            2u;
        const u32 slot_limit=
            z72_mode==&z72_uhd && !NEF_SLOT_ENCODE ? 2u :
            QUEUE_SIZE;
        const int private_pool=z72_mode==&z72_uhd && z72_clip_fps_num==30000u &&
                               compression==RAW_COMPRESSION_MIXED &&
                               !RECORD_ONLY() && (log.route.settings&4u) &&
                               log.route.descriptor_valid==1u && log.route.descriptor_slot==0u;
        /* Secure two full-size compressed destinations first. If the RAW
         * reserve cannot be allocated, keep using ordinary output slots. */
        for (u32 pass=0;pass<pool_count;++pass) {
            const u32 pool=private_pool ? 1u-pass : pass;
            if (private_pool && !pool && frame_capacity>=2u) reserve_prefetch_buffer();
            while (frame_capacity<slot_limit) {
                u32 info[4];
                u32 id=WORD(0xb1f7cbacu+pool*20u);
                if ((int)id<=0 || CALL(0x10104788u,int,u32,u32 *)(id,info)) break;
                if (!log.allocated_slots[pool]) {
                    log.free_bytes[pool]=info[2];
                    log.largest_block[pool]=info[3];
                }
                /* Keep headroom for ordinary services when adding optional slots. */
                u32 reserve=0x200000u;
                if (z72_mode==&z72_uhd) reserve=0x80000u;
                if (info[1] || info[3]<request || (frame_capacity && info[2]<request+reserve)) break;
                void *owner=CALL(0x1034fe31u,void *,u32,u32)(request,pool);
                if (!owner) break;
                u32 address=((u32)owner+alignment-1u)&~(alignment-1u);
                if (!z72_raw_identity_span(address,span)) {
                    CALL(0x1034fe7fu,void,void *)(owner);
                    break;
                }
                frame_owners[frame_capacity]=owner;
                frame_slots[frame_capacity++]=(struct packet *)address;
                ++log.allocated_slots[pool];
                invalidate_dma_pixels(address,span);
                /* Packed DMA rewrites only the raster. Initialize its page padding once,
                 * before handing the slot to the producer. */
                if (z72_mode==&z72_hd || packed_uhd) {
                    const u32 used=(packed_uhd ? WRITE_ALIGNMENT : 0u)+64u+clip_pixel_bytes();
                    void *pad=(void *)(address+used);
                    CALL(0x10361035u,void,void *,u32)(pad,span-used);
                    clean_bytes(pad,span-used);
                }
            }
        }
        timing_header[11]=frame_capacity;
        /* Direct NEF encoding can share one slot with the writer in turn.
         * The producer waits for consumed before reusing it. */
        const u32 min_slots=!STAGED_NEF_INPUT && z72_mode==&z72_uhd &&
                            (packed_uhd || !NEF_SLOT_ENCODE) ? 2u : 1u;
        if (frame_capacity<min_slots) {
            prepare_error="RAW: no full frame buffer";
            finish(WRITE_FAILED);
            return;
        }
        if (nef_capture_stopping()) {
            prepare_error="RAW: stopped before output ready";
            finish(NATIVE_STOP);
            return;
        }
        file=open_clip();
        if (file<0) { prepare_error=OPEN_FAILED_LABEL; finish(WRITE_FAILED); return; }
        log.nef_segment.open_progress_ms=WORD(MOVIE_PROGRESS_MS);
        header[4]=header[11]=z72_mode->width;
        header[5]=header[12]=z72_mode->height;
        header[6]=z72_mode->stride;
        header[15]=z72_mode->limit;
        const u32 nef_version=8u;
        header[1]=z72_mode==&z72_uhd ? nef_version : FORMAT_VERSION;
        header[9]=z72_mode==&z72_uhd ? NEF_FRAME_STEP : FRAME_STEP;
        header[8]=z72_clip_fps_num;
        if (z72_fractional_fps_num(z72_clip_fps_num)) header[9]=1001u;
        clean_bytes(header,sizeof(header));
        if (PCM_STREAM_MODE) {
            header[1]=z72_mode==&z72_uhd && !packed_uhd ? 9u : 10u;
            clip_timeout_choice=load(&raw_timeout_choice);
            if (z72_mode==&z72_uhd || hd_nef
                || clip_timeout_choice!=RAW_TIMEOUT_STOP
            ) header[1]=MIXED_VERSION;
            log.compression.mixed_active=load(&prefetch_enabled) || (hd_nef && compression==RAW_COMPRESSION_MIXED);
            header[15]=0;
            same_card_pages.enabled=z72_mode==&z72_uhd && same_card_cfexpress();
            sync_install(!RECORD_ONLY() && movie_stem[0]);
            if (hd_live_capture() && load(&mov_sync.enabled)) header[1]=MIXED_VERSION;
            if (!write_stream_header()) {
                prepare_error="RAW: header write failed";
                finish(WRITE_FAILED);
                return;
            }
            RAW_TRACE(wait_stage,RAW_RECORDING);
            publish(&state,ARMED);
            return;
        }
        if (z72_mode==&z72_uhd && same_card_cfexpress()) {
            same_card_pages.enabled=1;
            same_card_pages.pending=sizeof(header);
            CALL(0x10360f44u,void,void *,const void *,u32)(same_card_pages.tail,header,sizeof(header));
        } else
        if (!write_bytes(header,sizeof(header))) {
            prepare_error="RAW record: write failed";
            finish(WRITE_FAILED);
            return;
        }
        publish(&state,ARMED);
        return;
    }
    const u32 written=load(&consumed);
    const u32 first=0;
    const u32 ready=load(&produced), writable=ready;
    if (current==FINISHED) {
        log.session.produced=ready;
        log.session.written=written;
        log.session.last_ordinal=segment_last_ordinal;
        log.session.reason=footer.reason;
    }
    if (PCM_STREAM_MODE && !service_metadata(written,current==FINISHED && (written>=writable || load(&card_error))))
        publish(&card_error,1u);
    if (!load(&card_error) && written<writable) {
        if (PCM_STREAM_MODE && frame_needs_file(written) &&
            !start_next_segment(written)) {
            publish(&card_error,1u);
            return;
        }
        if (PCM_STREAM_MODE && !written) {
            pcm_clip.active=1;
            pcm_clip.anchor=queued_packet(written)->start_tick;
            timeline_anchor=pcm_clip.anchor;
        }
        pcm_poll(PCM_LIMIT);
        if (!written && load(&mov_sync.enabled)) mov_sync.first_ordinal=queued_packet(written)->ordinal;
        u32 start=tick();
        int saved=write_queued_aligned(written);
        if (!saved) {
            log.session.failure=5;
            publish(&card_error,1u);
            return;
        }
        record_write_time(written-first,start,ready-written);
        if (!written && z72_mode==&z72_uhd && RECORD_ONLY() && clip_path[0]=='A')
            snapshot_nvme_admin(NVME_ADMIN_FIRST_WRITE);
        publish(&consumed,written+1u);
        if (volume_lock_held) {
            const u32 next=written+1u,depth=load(&produced)-next,begin=tick();
            if (frame_needs_file(next)) {
                release_volume_lock();
                return;
            }
            const int ok=write_queued_aligned(next);
            release_volume_lock(); /* Covers a packet rejected before its bulk write. */
            if (!ok) {
                log.session.failure=5;
                publish(&card_error,1u);
            }
            else {
                record_write_time(next-first,begin,depth);
                publish(&consumed,next+1u);
            }
        }
        return;
    }
    if (current!=FINISHED) return;
    if (!prefetch_quiesce()) return;
    if (load(&nef_pending)) return;
    if (load(&dma_pending_channel)) return;
    if (load(&profile_busy)) return;
    if (prepare_error) { close_clip(prepare_error,0); return; }
    if (load(&card_error)) { close_clip("RAW record: write failed",0); return; }
    footer.magic=0x444e455au; /* ZEND */
    footer.bytes=sizeof(footer);
    const u32 saved_count=written-first;
    const u32 local_count=saved_count-segment_first;
    footer.produced=footer.written=local_count;
    clean_bytes(&footer,sizeof(footer));
    int saved=
        PCM_STREAM_MODE ? write_bytes(&footer,sizeof(footer)) :
        write_timing(local_count)
        && pcm_write_track(local_count)
        && write_bytes(&footer,sizeof(footer));
    if (!saved) log.session.failure=6;
    int normal=footer.reason==COMPLETE || footer.reason==NATIVE_STOP || footer.reason==USER_STOP;
    int pair_next=0;
    close_clip(!saved ? "RAW record: write failed" :
               !saved_count ? "RAW record: saved, no pixels" :
               normal ? "RAW record: saved clip" : "RAW record: saved partial clip",pair_next);
}

static void arm_mode(void);
static void card_worker(void *arg)
{
    (void)arg;
    publish(&writer_stack_anchor,stack_pointer());
    u32 last_check=0;
    for (;;) {
        const u32 phase=load(&state);
        if ((phase==IDLE || (phase==WAIT_PROFILE && !movie_started && tick()-last_check>=20u)) &&
            !BYTE(MOVIE_PHASE) && !BYTE(RECORDER_PHASE) && load(&mov_sink_state)!=MOV_SINK_ACTIVE) {
            last_check=tick();
            const int enabled=movie_selected() && raw_enabled();
            if (enabled && raw_format_supported()) {
                if (phase==IDLE) arm_mode();
            } else {
                if (phase==WAIT_PROFILE) {
                    prepare_error="RAW: standby cancelled";
                    finish(NATIVE_STOP);
                }
                mov_sink_uninstall();
                RAW_TRACE(arm_status,enabled ? RAW_ARM_UNSUPPORTED : RAW_ARM_NOT_ATTEMPTED);
            }
        }
        const u32 before=load(&consumed);
        if (load(&state)==ARMED) pcm_poll(PCM_LIMIT);
        writer_step();
        const u32 after=load(&consumed);
        if (before!=after && after<load(&produced)) continue;
        CALL(0x103dc539u,void,u32)(load(&state)==IDLE ? 20u : 1u);
    }
}

static int start_worker(struct worker_task *task,void (*entry)(void *),u32 core_mask)
{
    if (task->started) return 1;
    if (!(int)task->control[0]) {
        const u32 *source=CALL(0x103d3dffu,const u32 *,u32)(0x10005);
        u32 address=(u32)source;
        if ((address&3u) || !((address>=0x10020000u && address<=0x12497b78u-sizeof(task->descriptor)) ||
            (address>=0xb1800000u && address<=0xb5f00000u-sizeof(task->descriptor)))) return 0;
        for (u32 i=0;i<7u;++i) task->descriptor[i]=source[i];
        task->descriptor[0]=(task->descriptor[0]&~255u)|core_mask;
        /* Keep the RAW copy below the native GUISRV (priority 26). */
        if (task==&capture_task
            || task==&prefetch_task
        ) task->descriptor[1]=Z72_RAW_PREVIEW_PRIORITY;
        task->descriptor[2]=8192u;
        task->descriptor[6]&=0xffffu;
        CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task->control,entry,task->descriptor);
    }
    task->started=(int)task->control[0]>0 && !CALL(0x103606dfu,int,void *)(task->control);
    return task->started;
}

static int start_workers(void)
{
    const int ready=start_worker(&capture_task,capture_worker,1u) && start_worker(&card_task,card_worker,2u);
    if (!ready) RAW_TRACE(arm_status,RAW_ARM_WORKER);
    return ready;
}

void raw_update_live(void)
{
    if (movie_selected() && raw_enabled()) start_workers();
}

static void arm_mode(void)
{
    if (!movie_selected()) return;
    if (WORD(MEDIA_TABLE_SLOT)!=MEDIA_TABLE_AB) {
        RAW_TRACE(arm_status,RAW_ARM_STORAGE_MAP);
        record_label(1,"RAW CFB: storage map unavailable");
        return;
    }
    if (!STAGED_NEF_INPUT && !mov_sink_install()) {
        RAW_TRACE(arm_status,RAW_ARM_MOV_CALLBACKS);
        record_label(1,"RAW record: MOV hook unavailable");
        return;
    }
    if (!z72_movie_hook_replace(RAW_IRQ_SLOT,RAW_IRQ_NATIVE,(u32)raw_irq)) {
        RAW_TRACE(arm_status,RAW_ARM_IRQ);
        record_label(1,"RAW record: IRQ unavailable");
        return;
    }
    publish(&stop_requested,0);
    RAW_TRACE(arm_status,RAW_ARM_OK);
    begin_clip();
}

/* The recorder reads property 0xc3a into its private snapshot at 10458322.
 * Scope the override to the movie UI job that builds both card descriptors.
 * Keep the user's saved Nikon property and the native capacity checks. */
void raw_movie_ui(u32 events,void (*next)(u32))
{
    if (!movie_selected() || !raw_enabled() || !raw_format_supported()) {
        next(events);
        return;
    }
    const u32 settings=load(&raw_settings);
    /* C 1.70 handles REC start on bit 4 in 0x104584ce. */
    if (events&0x10u) raw_trace_request();

    /* The factory recorder still runs when its MOV handle is virtual.
     * Give that session the slot that actually receives the RAW clip. */
    const u32 dest=(settings&16u) ? ((settings>>2)&1u) : settings>>6;
    if (dest==2) {

        next(events);
        return;
    }
    if (events&1u) {
        CALL(0x103dc539u,void,u32)(200);
        CALL(0x10458277u,void,void)();
        CALL(0x10457045u,void,void)();
        events&=~1u;
    }
    volatile unsigned char *slot=(volatile unsigned char *)0xb298239cu;
    const unsigned char choice=dest==0 ? 1 : 0;
    CALL(0x10360f19u,void,u32)(0xb188abdcu);
    *slot=choice;
    CALL(0x10360f13u,void,u32)(0xb188abdcu);
    next(events);
    CALL(0x10360f19u,void,u32)(0xb188abdcu);
    *slot=(unsigned char)CALL(0x10100491u,u32,u32)(0xc3a);
    CALL(0x10360f13u,void,u32)(0xb188abdcu);
}

int raw_enabled(void)
{
    return !(load(&raw_settings)&1u);
}

int raw_recording(void)
{
    return load(&state)==ARMED && load(&consumed) && !load(&card_error) &&
           !load(&stop_requested) && BYTE(MOVIE_PHASE)==1u && !WORD(PENDING_STOP);
}

u32 raw_options(void)
{
    return load(&raw_settings)|(load(&raw_split_choice)<<8)|(load(&raw_timeout_choice)<<16)|
        (load(&raw_compression_choice)<<24)|(load(&raw_mov_sync_choice)==RAW_MOV_SYNC_OFF ? RAW_CFG_SYNC_OFF : 0u);
}

int raw_apply_options(u32 options,int persist)
{
    const int unchanged=options==raw_options();
    if (unchanged && !persist) return 1;
    if (BYTE(MOVIE_PHASE) || BYTE(RECORDER_PHASE) || load(&mov_sink_state)==MOV_SINK_ACTIVE ||
        load(&state)==ARMED || load(&state)==FINISHED) return 0;
    if (unchanged) return raw_save_options(options);
    const int enable=!(options&1u) && !raw_enabled();
    if (enable && !z72_movie_mode_claim(Z72_MOVIE_RAW)) return 0;
    if (!(options&1u) && movie_selected() && !start_workers()) goto failed;
    if (persist && !raw_save_options(options)) goto failed;
    if (options&1u) publish(&stop_requested,1);
    publish(&raw_split_choice,(options>>8)&255u);
    publish(&raw_timeout_choice,(options>>16)&255u);
    publish(&raw_compression_choice,(options&~RAW_CFG_SYNC_OFF)>>24);
    publish(&raw_mov_sync_choice,(options&RAW_CFG_SYNC_OFF) ? RAW_MOV_SYNC_OFF : RAW_MOV_SYNC_ON);
    publish(&raw_settings,options&255u);
    if (options&1u) z72_movie_mode_release(Z72_MOVIE_RAW);
    return 1;
failed:
    if (enable) z72_movie_mode_release(Z72_MOVIE_RAW);
    return 0;
}
