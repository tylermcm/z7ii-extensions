/* SPDX-License-Identifier: MIT */
#include "subject_af.h"
#include "photo_release.h"
#include "subject_af_face_frame.h"
#include "subject_af_face.h"
#include "features.h"
#include "display_state.h"
#include "host_version.h"
#ifdef Z72_BIRD_S4
#include "inline_call.h"
#endif

typedef z72_u32 u32;
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(volatile uint16_t *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,b) __atomic_store_n(&(a),b,__ATOMIC_RELEASE)

enum {
    ASSOCIATE_NATIVE=0x10271de5u, ASSOCIATE_200=0xb186b1c4u, ASSOCIATE_203=0xb186bdc4u,
    RECOGNITION_FRAME=0xb25ef020u,
    DISPLAY_SUBSCRIBERS=0xb25d874cu, DISPLAY_NATIVE=0x104be877u,
    DISPLAY_EVENT=0x04380001u, DISPLAY_BYTES=0x464u, DISPLAY_MAX_EXTENT=8256u,
    FACE_SLOT=0x18000u, FACE_WIDTH=Z72_SUBJECT_AF_WIDTH, FACE_HEIGHT=Z72_SUBJECT_AF_HEIGHT,
    WIDE_RECT=0xb23cce18u, WIDE_MODE=0xb1866d5du, FULL_WIDTH=8256u, FULL_HEIGHT=5504u,
    CAPTURE_INTERVAL_MS=65u, BIRD_SEARCH_INTERVAL_MS=32u, FRESH_SOURCE_MS=125u, MAX_SOURCE_MS=650u,
    AREA_MASK=7u, PROVIDER_SHIFT=3u, PROVIDER_MASK=255u, BANK_BIT=0x800u,
    SHORT_LUMA=0x1000u, ROUTE_SHIFT=13u, ROUTE_MASK=7u<<ROUTE_SHIFT, EPOCH_STEP=0x10000u,
    INPUT_IDLE=0, INPUT_FILLING, INPUT_READY, INPUT_BUSY
};
_Static_assert(Z72_FEATURE_COUNT<=PROVIDER_MASK,"Subject AF provider IDs fit the epoch");

/* input_state protects the capture slot and its metadata. The worker can own
 * the other slot until it has sent the request and sampled the tracking seed. */
static _Alignas(64) unsigned char snapshots[2][FACE_SLOT];
static u32 display_snapshot[DISPLAY_BYTES/4],display_lock;
static struct z72_subject_af_task inference_task;
static u32 generation,input_state,input_slot,result_lock,last_capture,last_generation,installed,inference_event;
static u32 associate_hooked;
static void (*observer)(u32 job);
static struct z72_subject_af_frame sample;
#ifdef Z72_BIRD_S4
/* The active auto-area preview can only reuse a candidate actually handed to Nikon.
 * Protected by result_lock, independently of a newer, unchecked detection. */
static struct {
    struct z72_subject_af_hit hit;
    u32 epoch,tick;
} auto_candidate;
#endif

/* Inference can finish after the selector moves, even when both banks
 * have the same native area and subject. The bank travels with every job. */
static u32 epoch_bank(u32 epoch) { return !!(epoch&BANK_BIT); }

static int subject_live(u32 bank,u32 area,u32 focus)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    return area && z72_live_display_state(bank) && !(menu>=1u && menu<=3u) &&
        !(playback>=1u && playback<=3u) && z72_af_supported(bank,focus) && z72_af_area(bank)==area;
}

static const struct z72_subject_af_detector *owner_at(u32 epoch);

static int subject_mode(u32 epoch)
{
    u32 area=epoch&AREA_MASK,bank=epoch_bank(epoch);
    return area && z72_subject_af_detector_enabled(owner_at(epoch),bank) &&
        bank==z72_af_bank() && subject_live(bank,area,z72_af_focus(bank)) &&
        z72_af_subject(bank,area)==Z72_SUBJECT_AF_BACKING;
}

int z72_subject_af_roi_get(u32 area,struct z72_subject_af_roi *roi)
{
    *roi=(struct z72_subject_af_roi){0,0,FACE_WIDTH,FACE_HEIGHT};
    if (area==Z72_SUBJECT_AF_AUTO) return 1;
    if (area!=Z72_SUBJECT_AF_WIDE || BYTE(WIDE_MODE)!=Z72_SUBJECT_AF_WIDE) return 0;
    /* Native Wide L focus rectangle, in the full AF grid. Two snapshots
     * reject a torn update from the multi selector or geometry editor. */
    u32 a=WORD(WIDE_RECT),b=WORD(WIDE_RECT+4u);
    if (a!=WORD(WIDE_RECT) || b!=WORD(WIDE_RECT+4u)) return 0;
    u32 left=a&65535u,top=a>>16,right=b&65535u,bottom=b>>16;
    if (left>=right || top>=bottom || right>FULL_WIDTH || bottom>FULL_HEIGHT) return 0;
    *roi=(struct z72_subject_af_roi){
        z72_subject_af_div(left*FACE_WIDTH,FULL_WIDTH),z72_subject_af_div(top*FACE_HEIGHT,FULL_HEIGHT),
        z72_subject_af_div(right*FACE_WIDTH+FULL_WIDTH-1u,FULL_WIDTH),
        z72_subject_af_div(bottom*FACE_HEIGHT+FULL_HEIGHT-1u,FULL_HEIGHT)
    };
    return 1;
}

unsigned z72_subject_af_luma_rows(u32 epoch)
{
    return (epoch&SHORT_LUMA) ? Z72_MOVIE_AF_HEIGHT : FACE_HEIGHT;
}

static int subject_input_roi(u32 epoch,struct z72_subject_af_roi *roi)
{
    if (!z72_subject_af_roi_get(epoch&AREA_MASK,roi)) return 0;
    u32 rows=z72_subject_af_luma_rows(epoch);
    if (roi->bottom>rows) roi->bottom=rows;
    return roi->top<roi->bottom;
}

/* The menu owns the selection. The worker can change only the model
 * within that selection, invalidating all earlier hits with one CAS. */
static const struct z72_subject_af_detector *specialists[Z72_SUBJECT_AF_MODEL_COUNT];
_Static_assert(Z72_SUBJECT_AF_MODEL_COUNT<=8,"AF routes fit the epoch");

static const struct z72_subject_af_detector *owner_at(u32 epoch)
{
    return z72_feature_registry[((epoch>>PROVIDER_SHIFT)&PROVIDER_MASK)-1u]->subject_af;
}

static u32 route_at(u32 epoch) { return (epoch&ROUTE_MASK)>>ROUTE_SHIFT; }

static const struct z72_subject_af_detector *detector_at(u32 epoch)
{
    const struct z72_subject_af_detector *specialist=specialists[route_at(epoch)];
    return specialist ? specialist : owner_at(epoch);
}

static unsigned face_route(u32 epoch)
{
    u32 model=route_at(epoch);
    return model==Z72_SUBJECT_AF_PEOPLE ? Z72_FACE_PEOPLE :
           model==Z72_SUBJECT_AF_PET ? Z72_FACE_ANIMALS : 0;
}

u32 z72_subject_af_face_epoch(unsigned subject)
{
    u32 epoch=LOAD(generation);
    /* Keep the low mode bits at ON for the pet peer protocol. */
    u32 bank=epoch_bank(epoch);
    return face_route(epoch)==subject && bank==z72_af_selector() &&
        z72_subject_af_detector_enabled(owner_at(epoch),bank) ? (epoch&~3u)|1u : 0;
}

static void copy(void *out,const void *in,u32 count)
{
    NATIVE(0x10360f44u,void,void *,const void *,u32)(out,in,count);
}

#include "subject_af_follow.h"
#include "subject_af_interframe.h"

static unsigned clipped_size(unsigned size,unsigned center,unsigned extent)
{
    unsigned half=extent-1-center;
    if (half>center) half=center;
    return size>2*half ? 2*half : size;
}

int z72_subject_af_make_box(const struct z72_subject_af_hit *hit,unsigned width,unsigned height,
                           struct z72_subject_af_box *box)
{
    box->x=((z72_u32)hit->x*width)>>16;
    box->y=((z72_u32)hit->y*height)>>16;
    box->width=clipped_size(((z72_u32)hit->width*width)>>16,box->x,width);
    box->height=clipped_size(((z72_u32)hit->height*height)>>16,box->y,height);
    return box->width>=2 && box->height>=2;
}

int z72_subject_af_start_task(struct z72_subject_af_task *task,unsigned affinity,void (*entry)(void *))
{
    if (task->started) return 1;
    if (!(int)task->control[0]) {
        const z72_u32 *source=NATIVE(0x103d3dffu,const z72_u32 *,z72_u32)(0x10005u);
        z72_u32 address=(z72_u32)source;
        unsigned bytes=sizeof(task->descriptor);
        if ((address&3u) || !((address>=0x10020000u && address<=0x12497b78u-bytes) ||
            (address>=0xb1800000u && address<=0xb5f00000u-bytes))) return 0;
        for (unsigned i=0;i<7;++i) task->descriptor[i]=source[i];
        task->descriptor[0]=(task->descriptor[0]&~255u)|affinity;
        task->descriptor[1]=30; /* Below the native GUI's priority 26. */
        task->descriptor[2]=8192;
        task->descriptor[6]&=0xffffu;
        NATIVE(0x103dc46bu,int,void *,void (*)(void *),void *)(task->control,entry,task->descriptor);
    }
    task->started=(int)task->control[0]>0 && !NATIVE(0x103606dfu,int,void *)(task->control);
    return task->started;
}

static void subject_set_eye(u32 job,u32 entry,const struct z72_subject_af_box *box,
                            const struct z72_subject_af_roi *roi,const struct z72_subject_af_eye *eye,
                            struct z72_subject_af_eye_output *output,u32 rows)
{
    if (!(BYTE(job+0x1cu)&0x40u)) {
        __atomic_fetch_add(&output->no_stage,1u,__ATOMIC_RELAXED);
        return;
    }
    unsigned x=box->x+eye->dx,y=box->y+eye->dy,side=eye->side;
    if (!z72_subject_af_contains(roi,x,y) || x<side/2 || y<side/2 ||
        x+side/2>=FACE_WIDTH || y+side/2>=rows) return;
    /* C 1.70 FD record, same two 5-halfword eye slots as people AF.
     * The bird model resolves one visible eye, in image-left/right order. */
    u32 slot=entry+0x24u+(eye->dx>0 ? 10u : 0u);
    HALF(slot)=x;
    HALF(slot+2u)=y;
    HALF(slot+4u)=side;
    HALF(slot+6u)=side;
    HALF(slot+8u)=650u;
    __atomic_fetch_add(&output->submitted,1u,__ATOMIC_RELAXED);
}

static int subject_set_candidate(z72_u32 job,const struct z72_subject_af_hit *hit,
                                 const struct z72_subject_af_roi *roi,const struct z72_subject_af_eye *eye,
                                 struct z72_subject_af_eye_output *output,u32 rows)
{
    struct z72_subject_af_box box;
    if (!z72_subject_af_make_box(hit,FACE_WIDTH,FACE_HEIGHT,&box) || box.y>=rows) return 0;
    if (rows!=FACE_HEIGHT) {
        box.height=clipped_size(box.height,box.y,rows);
        if (box.height<2) return 0;
    }

    /* Clear both eye slots before publishing one 56-byte FD record. */
    z72_u32 entry=job+0x1c8u;
    for (unsigned offset=0;offset<56;offset+=4) WORD(entry+offset)=0;
    HALF(entry)=box.x;
    HALF(entry+2)=box.y;
    HALF(entry+4)=box.width;
    HALF(entry+6)=box.height;
    BYTE(entry+8)=BYTE(job+0x1b8u);
    HALF(entry+0x0c)=1000;
    if (output && eye->side) subject_set_eye(job,entry,&box,roi,eye,output,rows);
    WORD(job+0x1c4u)=1;
    return 1;
}

static const unsigned char *subject_capture(u32 image,u32 epoch,u32 tick,struct z72_subject_af_roi roi,
                                            u32 interval)
{
    u32 expected=INPUT_IDLE;
    if (!__atomic_compare_exchange_n(&input_state,&expected,INPUT_FILLING,0,
                                    __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return 0;
    if (epoch==last_generation && tick-last_capture<interval) {
        STORE(input_state,INPUT_IDLE);
        return 0;
    }
    last_capture=tick;
    last_generation=epoch;
    sample=(struct z72_subject_af_frame){epoch,tick,z72_af_focus(epoch_bank(epoch)),epoch&AREA_MASK,roi};
    z72_face_copy_luma(snapshots[input_slot],(const void *)image,z72_subject_af_luma_rows(epoch));
    return snapshots[input_slot];
}

static void subject_publish(int bird)
{
    STORE(input_state,INPUT_READY);
    if (bird && (int)inference_event>0)
        NATIVE(0x103610cdu,void,u32 *,u32)(&inference_event,1u);
}

int z72_subject_af_frame_current(const struct z72_subject_af_frame *frame,struct z72_subject_af_roi *roi)
{
    return frame->tick && z72_subject_af_current(frame->epoch) &&
        frame->focus==z72_af_focus(epoch_bank(frame->epoch)) && subject_input_roi(frame->epoch,roi);
}

int z72_subject_af_take_frame(const struct z72_subject_af_detector *detector,unsigned char *pixels,
                             struct z72_subject_af_frame *frame,u32 *age,u32 max_age)
{
    u32 epoch=LOAD(generation),ready=INPUT_READY;
    if (!(epoch&AREA_MASK) || detector_at(epoch)!=detector ||
        !__atomic_compare_exchange_n(&input_state,&ready,INPUT_BUSY,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return 0;
    struct z72_subject_af_roi roi;
    u32 elapsed=z72_subject_af_tick()-sample.tick;
    int current=sample.epoch==epoch && elapsed<=max_age && z72_subject_af_frame_current(&sample,&roi);
    if (current) {
        copy(pixels,snapshots[input_slot],FACE_SLOT);
        *frame=sample;
        *age=elapsed;
    }
    STORE(input_state,INPUT_IDLE);
    return current;
}

static int subject_bird_pipeline(const struct z72_subject_af_detector *detector)
{
    return (int)inference_event>0 && detector->peer_model==Z72_SUBJECT_AF_BIRD && z72_subject_af_bird_peer_ready();
}

static int worker_enabled(u32 epoch)
{
    const struct z72_subject_af_detector *owner=owner_at(epoch);
    return owner->detect || owner->classify;
}

static u32 classify_frame(const struct z72_subject_af_frame *frame,const unsigned char *pixels,
                          struct z72_subject_af_hit *hit,unsigned *verified)
{
    static u32 previous,pending,last_tick,last_verify;
    u32 epoch=frame->epoch;
    const struct z72_subject_af_detector *owner=owner_at(epoch);
    if (!owner->classify) return epoch;
    enum z72_subject_af_model verify=Z72_SUBJECT_AF_LOCAL;
    u32 model=owner->classify(pixels,&frame->roi,&verify);
    struct z72_subject_af_roi live;
    if (!z72_subject_af_frame_current(frame,&live) ||
        live.left!=frame->roi.left || live.top!=frame->roi.top ||
        live.right!=frame->roi.right || live.bottom!=frame->roi.bottom) return 0;
    if (verify>0 && verify<Z72_SUBJECT_AF_MODEL_COUNT && specialists[verify] &&
        (route_at(epoch)==verify || !last_verify || frame->tick-last_verify>=3u*CAPTURE_INTERVAL_MS)) {
        last_verify=frame->tick;
        if (z72_subject_af_run_detector(specialists[verify],pixels,&frame->roi,epoch,frame->tick,hit)>0) {
            model=verify;
            *verified=verify;
        }
        if (!z72_subject_af_frame_current(frame,&live) ||
            live.left!=frame->roi.left || live.top!=frame->roi.top ||
            live.right!=frame->roi.right || live.bottom!=frame->roi.bottom) return 0;
    }
    /* Acquire immediately. Require two consecutive changes (including
     * misses) before dropping a live specialist. Never latch across gaps. */
    int stale=frame->tick-last_tick>MAX_SOURCE_MS;
    if (previous!=epoch || stale) pending=Z72_SUBJECT_AF_MODEL_COUNT;
    previous=epoch;
    last_tick=frame->tick;
    if (model==route_at(epoch)) {
        pending=Z72_SUBJECT_AF_MODEL_COUNT;
        return epoch;
    }
    if (route_at(epoch) && !stale && pending!=model) {
        pending=model;
        return epoch;
    }
    u32 next=((epoch+EPOCH_STEP)&~ROUTE_MASK)|(model<<ROUTE_SHIFT);
    return __atomic_compare_exchange_n(&generation,&epoch,next,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) ? next : 0;
}

static void subject_worker(void *unused)
{
    (void)unused;
    u32 last_epoch=0;
    for (;;) {
        u32 ready=INPUT_READY,selected=LOAD(generation);
        if ((!(selected&AREA_MASK) || worker_enabled(selected)) &&
            __atomic_compare_exchange_n(&input_state,&ready,INPUT_BUSY,0,
                                        __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
            struct z72_subject_af_frame frame=sample;
            u32 epoch=frame.epoch;
            int released=0;
            if (epoch==selected && (epoch&AREA_MASK) && z72_subject_af_current(epoch) &&
                z72_subject_af_tick()-frame.tick<=FRESH_SOURCE_MS) {
                const unsigned char *pixels=snapshots[input_slot];
                struct z72_subject_af_hit hit;
                unsigned verified=0;
                epoch=classify_frame(&frame,pixels,&hit,&verified);
                if (!epoch || !detector_at(epoch)->detect) {
                    STORE(input_state,INPUT_IDLE);
                    continue;
                }
                const struct z72_subject_af_detector *detector=detector_at(epoch);
                if (subject_bird_pipeline(detector)) {
                    input_slot^=1u;
                    STORE(input_state,INPUT_IDLE);
                    released=1;
                }
                if (epoch!=last_epoch && detector->reset) detector->reset();
                last_epoch=epoch;
                if (detector->hint) subject_follow_hint(detector,epoch,z72_subject_af_tick());
                if ((verified && verified==detector->peer_model) ||
                    z72_subject_af_run_detector(detector,pixels,&frame.roi,epoch,frame.tick,&hit)>0)
                    subject_follow_offer(detector,epoch,frame.tick,z72_subject_af_tick(),pixels,&hit,released);
            }
            if (!released) STORE(input_state,INPUT_IDLE);
        }
#ifdef BIRD_CASCADE_TRIAL
        for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
            const struct z72_subject_af_detector *detector=z72_feature_registry[i]->subject_af;
            if (detector && detector->idle) detector->idle();
        }
#endif
        u32 delay=(selected&AREA_MASK) && worker_enabled(selected) ? 10u : 60u;
        if ((int)inference_event>0) {
            u32 events=0;
            if (NATIVE(0x10361117u,int,u32 *,u32,u32 *,u32)(&inference_event,1u,&events,delay))
                NATIVE(0x103610d3u,void,u32 *,u32)(&inference_event,1u);
        } else NATIVE(0x103dc539u,void,u32)(delay);
    }
}

static int subject_read(const struct z72_subject_af_detector *detector,u32 epoch,u32 tick,const unsigned char *image,
                        const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit,u32 *source_tick,
                        struct z72_subject_af_eye *eye)
{
    if (detector->read) return detector->read(epoch,tick,image,roi,hit,source_tick);
    return subject_follow_read(detector,epoch,tick,image,roi,hit,eye,source_tick);
}

static u32 subject_gray(u32 job,u32 area,u32 height)
{
    u32 frame=WORD(job+0x180u),image=WORD(job+0xdcu),orientation=WORD(job+0x1b8u);
    if (z72_face_frame_status(job,frame,WORD(RECOGNITION_FRAME),image,area,height)!=ASSOC_NO_RESULT ||
        orientation>=8u || WORD(0xb186acc0u+4u*orientation)) return 0;
    return image;
}

static u32 subject_image(u32 job,u32 area,u32 height)
{
    u32 id=WORD(WORD(job+0x0cu)+4u);
    return id==0x200u || id==0x203u ? subject_gray(job,area,height) : 0;
}

#if defined(Z72_BIRD_S4) && !defined(Z72_AF_SELECTION_TRIAL)
/* Only the settings owner writes this generation. A fast OFF/ON must
 * invalidate old observations without restarting the subject detector. */
static u32 meter_session=1u;

int z72_subject_af_meter_enabled(void) { return LOAD(meter_session)&1u; }

void z72_subject_af_meter_set(u32 enabled)
{
    if (!!enabled!=z72_subject_af_meter_enabled())
        __atomic_add_fetch(&meter_session,1u,__ATOMIC_RELEASE);
}

#include "subject_af_timing.h"
#include "subject_af_meter.h"
#endif

static u32 subject_apply(u32 job,u32 epoch)
{
    u32 area=epoch&AREA_MASK,rows=z72_af_luma_height(job,epoch_bank(epoch));
    u32 image=subject_image(job,area,rows);
    if (!image) return 0;
    /* Reject detector replies and texture matches from the previous layout,
     * even when the selector and AF area have stayed in the same mode. */
    u32 layout=rows==Z72_MOVIE_AF_HEIGHT ? SHORT_LUMA : 0;
    if (layout!=(epoch&SHORT_LUMA)) {
        u32 replacement=((epoch+EPOCH_STEP)&~(SHORT_LUMA|ROUTE_MASK))|layout;
        if (!__atomic_compare_exchange_n(&generation,&epoch,replacement,0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return 0;
        epoch=replacement;
    }
    u32 id=WORD(WORD(job+0x0cu)+4u);
    struct z72_subject_af_roi roi;
    if (!subject_input_roi(epoch,&roi)) return 0;
    if (area==Z72_SUBJECT_AF_WIDE && !z72_subject_af_contains(&roi,HALF(job+0x19au),HALF(job+0x19cu))) return 0;
    u32 tick=z72_subject_af_tick(),source_tick=0;
    const struct z72_subject_af_detector *detector=detector_at(epoch);
    int bird=detector->peer_model==Z72_SUBJECT_AF_BIRD;
    u32 tracking=LOAD(afc_session);
    int pipeline=subject_bird_pipeline(detector);
    const unsigned char *captured=pipeline ? 0 : subject_capture(image,epoch,tick,roi,CAPTURE_INTERVAL_MS);
    if (detector->classify) {
        /* Face specialists own their asynchronous head/eye workers. Submit
         * only after the native stages, once per association job. */
        if (captured) subject_publish(0);
        if (z72_subject_af_current(epoch)) {
            unsigned subject=face_route(epoch);
            /* Keep native detections while the companion-only pet model pauses. */
            if (subject==Z72_FACE_ANIMALS && !z72_subject_af_burst_active()) WORD(job+Z72_FACE_COUNT)=0;
            if (subject) z72_face_dispatch(job,z72_face_focus(),area,subject);
        }
        return 0;
    }
    struct z72_subject_af_hit hit;
    int af_on=NATIVE(0x1022cfa7u,u32,u32)(0x5au)!=0;
    struct z72_subject_af_eye eye={0};
    int valid=0;
#ifdef Z72_BIRD_S4
    int wide_afc=bird && area==Z72_SUBJECT_AF_WIDE &&
        wide_afc_held(captured ? sample.focus : z72_af_focus(epoch_bank(epoch)),af_on);
#endif
    if (captured) {
#ifdef Z72_BIRD_S4
        /* The slot is still INPUT_FILLING. Search only the cached copy,
         * and publish it to the worker before any possible early return. */
        if (wide_afc) valid=wide_burst_match(captured,1,epoch,tick,&roi,&hit,&eye,&source_tick);
#endif
        subject_publish(bird);
    }
    if (!valid) valid=subject_read(detector,epoch,tick,(const unsigned char *)image,&roi,&hit,&source_tick,&eye);
#ifdef Z72_BIRD_S4
    /* Reacquire a fresh head only when the primary match is unavailable.
     * Let a valid Nikon match carry the track across a missed detection. */
    int recover=(tracking&1u) && !valid && bird && area==Z72_SUBJECT_AF_AUTO &&
        (id==0x200u || !WORD(job+0x708u) || WORD(job+0x718u)!=1u) &&
        epoch_bank(epoch)==Z72_AF_PHOTO && z72_af_focus(Z72_AF_PHOTO)==Z72_AF_CONTINUOUS;
    if (recover || (!valid && wide_afc && !captured))
        valid=wide_burst_match((const unsigned char *)image,0,epoch,tick,&roi,&hit,&eye,&source_tick);
#endif
    if (!z72_subject_af_current(epoch)) return 0;
    /* Only the selected detector publishes candidates on this backing mode. */
    WORD(job+0x1c4u)=0;
    u32 yielded=0;
    if ((tracking&1u) && valid && id==0x203u && (bird || detector->peer_model==Z72_SUBJECT_AF_AIRCRAFT) &&
        epoch_bank(epoch)==Z72_AF_PHOTO && z72_af_focus(Z72_AF_PHOTO)==Z72_AF_CONTINUOUS)
        yielded=afc_yield(job,epoch,tracking,source_tick,&hit,&roi,bird ? &afc_bird : &afc_aircraft);
    else afc_previous.epoch=0;
    /* Idle recognition uses the same candidate table as active AF. The
     * camera still controls when the lens starts focusing. */
    if (valid && !yielded && (af_on || detector->preview_candidates)) {
        if (detector->candidate_limit) {
            u32 w=z72_subject_af_fraction(detector->candidate_limit,FACE_WIDTH);
            u32 h=z72_subject_af_fraction(detector->candidate_limit,FACE_HEIGHT);
            if (hit.width>w) hit.width=w;
            if (hit.height>h) hit.height=h;
        }
        if (subject_set_candidate(job,&hit,&roi,&eye,detector->eye,rows)) {
            afc_previous.frame=WORD(job);
#ifdef Z72_BIRD_S4
            if (bird && detector->eye && area==Z72_SUBJECT_AF_AUTO &&
                !__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) {
                auto_candidate=(__typeof__(auto_candidate)){hit,epoch,tick};
                STORE(result_lock,0);
            }
#endif
            if (detector->candidate_applied) detector->candidate_applied(id,tick,source_tick,af_on);
        }
    }
#if defined(Z72_BIRD_S4) && !defined(Z72_AF_SELECTION_TRIAL)
    subject_meter_offer(epoch,tick,job,&eye);
#endif
    /* Update the candidate table before copying another inference frame. */
    if (pipeline && subject_capture(image,epoch,tick,roi,valid ? CAPTURE_INTERVAL_MS : BIRD_SEARCH_INTERVAL_MS))
        subject_publish(bird);
    return yielded;
}

static u32 subject_associate(u32 job)
{
    u32 epoch=LOAD(generation),yielded=0;
    if (LOAD(installed) && subject_mode(epoch)) yielded=subject_apply(job,epoch);
    /* Candidates are final here: Nikon's, or the module detector's above. */
    void (*watch)(u32)=LOAD(observer);
    if (watch) watch(job);
    u32 status=NATIVE(ASSOCIATE_NATIVE,u32,u32)(job);
    if (yielded && afc_selected()==yielded) {
        u32 record=afc_record(yielded);
        if (record && WORD(record)==WORD(job) && WORD(record+0xcu)==1) {
            struct afc_counts *counts=detector_at(epoch)->peer_model==Z72_SUBJECT_AF_BIRD ?
                &afc_bird : &afc_aircraft;
            STORE(counts->advanced,LOAD(counts->advanced)+1u);
        }
    }
    return status;
}

#ifdef Z72_BIRD_S4
/* The type 7 automatic-area list has a separate visibility bit. The wide
 * area subject uses type 5 and its secondary rectangle is already visible. */
static const struct z72_inline_site auto_draw_site={
    .site=0x106b852au,.original=0xfc1ff024u,.continuation=0x468169eau,.island=0x100fff38u
};
static u32 auto_display_epoch;

static u32 subject_auto_draw(u32 rects,u32 mode,u32 request,u32 draw)
{
    u32 epoch=LOAD(auto_display_epoch);
    int bird=epoch && epoch==LOAD(generation) && epoch_bank(epoch)==z72_af_selector() &&
        !mode && request==0xb1fa34e8u &&
        BYTE(request+4u)==7u && WORD(request+0x1b4u)==1u &&
        WORD(0xb181a5bcu)==0xb1fa375cu && BYTE(0xb1fa375cu+0x44u)==Z72_SUBJECT_AF_AUTO &&
        WORD(0xb1fa375cu+0xc0u)==display_snapshot[0xc0u/4] &&
        WORD(0xb1fa375cu+0xc4u)==display_snapshot[0xc4u/4];
    int reveal=bird && !BYTE(request+0xbu);
    if (reveal) BYTE(request+0xbu)=1;
    u32 count=NATIVE(0x106dcd6du,u32,u32,u32,u32,u32)(rects,mode,request,draw);
    if (reveal) BYTE(request+0xbu)=0;
    return count;
}
#endif

static int subject_preview_allowed(const struct z72_subject_af_detector *detector,u32 data)
{
    if (!detector->eye) return 1;
#ifdef Z72_BIRD_S4
    /* Existing Nikon geometry and selectable alternatives take precedence. */
    if (WORD(data+0x348u)) {
        return BYTE(data+0x44u)==Z72_SUBJECT_AF_AUTO && WORD(data+0x348u)==1u;
    }
    if (BYTE(data+0x44u)==Z72_SUBJECT_AF_AUTO) return 1;
    /* Keep the wide bird overlay while focusing. Only the display snapshot
     * uses the recent in-area hit; subject_apply still checks the live patch. */
    if (BYTE(data+0x44u)==Z72_SUBJECT_AF_WIDE && detector->peer_model==Z72_SUBJECT_AF_BIRD) return 1;
    return !NATIVE(0x1022cfa7u,u32,u32)(0x5au) && !NATIVE(0x1022cfa7u,u32,u32)(0x58u);
#else
    (void)data;
    return 0;
#endif
}

static int associate_native(void)
{
    return WORD(ASSOCIATE_200)==ASSOCIATE_NATIVE && WORD(ASSOCIATE_203)==ASSOCIATE_NATIVE &&
        WORD(ASSOCIATE_NATIVE-1u)==0x6841b510u;
}

static int associate_hook(void)
{
    if (LOAD(associate_hooked)) return 1;
    if (!associate_native()) return 0;
    STORE(WORD(ASSOCIATE_200),(u32)subject_associate);
    STORE(WORD(ASSOCIATE_203),(u32)subject_associate);
    STORE(associate_hooked,1);
    return 1;
}

int z72_subject_af_observe(void (*watch)(u32 job))
{
    if (!associate_hook()) return 0;
    STORE(observer,watch);
    return 1;
}

static void subject_display(u32 event,u32 data)
{
    u32 epoch=LOAD(generation),area=epoch&AREA_MASK;
    u32 forwarded=data;
    /* The short movie plane goes through Nikon's FD association and
     * display transform. The synthetic overlay uses full-plane geometry. */
    if (event==DISPLAY_EVENT && data && area && !(epoch&SHORT_LUMA) && BYTE(data+0x44u)==area &&
        !BYTE(data+0x61u) && (BYTE(data+0x62u)==0 || BYTE(data+0x62u)==2) && subject_mode(epoch) &&
        !detector_at(epoch)->classify && subject_preview_allowed(detector_at(epoch),data)) {
        u32 w=HALF(data+0xbcu),h=HALF(data+0xbeu);
        struct z72_subject_af_roi roi;
        struct z72_subject_af_hit hit;
        struct z72_subject_af_box box;
        int valid=w>1 && w<=DISPLAY_MAX_EXTENT && h>1 && h<=DISPLAY_MAX_EXTENT && z72_subject_af_roi_get(area,&roi) &&
            subject_read(detector_at(epoch),epoch,z72_subject_af_tick(),0,&roi,&hit,0,0) &&
            z72_subject_af_make_box(&hit,w,h,&box);
        int replace=valid || WORD(data+0x348u),existing=0;
#ifdef Z72_BIRD_S4
        int automatic=area==Z72_SUBJECT_AF_AUTO && detector_at(epoch)->eye;
        existing=automatic && WORD(data+0x348u);
        /* Preserve Nikon's precise geometry. Only reveal a hidden native
         * rectangle when its center lies inside the current bird box. */
        if (existing) {
            u32 x=(HALF(data+0xc0u)+HALF(data+0xc4u))/2u;
            u32 y=(HALF(data+0xc2u)+HALF(data+0xc6u))/2u;
            replace=valid && HALF(data+0xc0u)<HALF(data+0xc4u) && HALF(data+0xc2u)<HALF(data+0xc6u) &&
                x>=box.x-box.width/2 && x<=box.x+box.width/2 &&
                y>=box.y-box.height/2 && y<=box.y+box.height/2;
        }
#endif
        if (replace && z72_subject_af_current(epoch) &&
            !__atomic_exchange_n(&display_lock,1,__ATOMIC_ACQUIRE)) {
            copy(display_snapshot,(const void *)data,DISPLAY_BYTES);
            forwarded=(u32)display_snapshot;
#ifdef Z72_BIRD_S4
            if (automatic) STORE(auto_display_epoch,epoch);
#endif
            WORD(forwarded+0x348u)=valid;
            if (valid && !existing) {
                WORD(forwarded+0xc0u)=(box.x-box.width/2)|((box.y-box.height/2)<<16);
                WORD(forwarded+0xc4u)=(box.x+box.width/2)|((box.y+box.height/2)<<16);
            }
        }
    }
    NATIVE(DISPLAY_NATIVE,void,u32,u32)(event,forwarded);
    if (forwarded!=data) {
#ifdef Z72_BIRD_S4
        STORE(auto_display_epoch,0);
#endif
        STORE(display_lock,0);
    }
}

int z72_subject_af_prepare(void)
{
    if (installed) return 1;
    if ((!LOAD(associate_hooked) && !associate_native()) || WORD(0xb1866d88u)!=0x106d103du)
        return 0;
    u32 slot=0;
    for (u32 i=0;i<4;++i)
        if (WORD(DISPLAY_SUBSCRIBERS+4u*i)==DISPLAY_NATIVE) slot=DISPLAY_SUBSCRIBERS+4u*i;
    if (!slot) return 0;
#ifndef Z72_BIRD_S4
    /* Without the event S4 uses the single-slot path. The AF
     * callback never signals the RTOS and cannot queue a second bird frame
     * during inference. The worker sleeps between frames even under load. */
    if (!inference_event && z72_host_detect()==Z72_HOST_R5)
        NATIVE(0x10361083u,void,u32 *)(&inference_event);
#endif
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_subject_af_detector *d=z72_feature_registry[i]->subject_af;
        if (d && d->peer_model && d->detect) specialists[d->peer_model]=d;
    }
    if (!z72_subject_af_start_task(&inference_task,2u,subject_worker)) return 0;
    if (!associate_hook()) return 0;
    STORE(WORD(slot),(u32)subject_display);
    STORE(installed,1);
    return 1;
}

int z72_subject_af_current(u32 epoch)
{
    return epoch==LOAD(generation) && subject_mode(epoch);
}

void z72_subject_af_invalidate(const struct z72_subject_af_detector *detector,u32 bank)
{
    u32 epoch=LOAD(generation);
    do {
        if (!(epoch&AREA_MASK) || epoch_bank(epoch)!=bank || owner_at(epoch)!=detector) return;
    } while (!__atomic_compare_exchange_n(&generation,&epoch,(epoch+EPOCH_STEP)&~ROUTE_MASK,0,
                                         __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
}

int z72_subject_af_active(const struct z72_subject_af_detector *detector)
{
    u32 epoch=LOAD(generation);
    return (epoch&AREA_MASK) && owner_at(epoch)==detector && epoch_bank(epoch)==z72_af_bank() &&
        z72_subject_af_detector_enabled(detector,epoch_bank(epoch));
}

int z72_subject_af_custom_mode(void)
{
    return subject_mode(LOAD(generation));
}

void z72_subject_af_set(const struct z72_subject_af_detector *detector,u32 area,u32 bank)
{
    u32 epoch=LOAD(generation);
    u32 owner=0;
    if (area) {
        for (u32 i=0;i<Z72_FEATURE_COUNT;++i)
            if (z72_feature_registry[i]->subject_af==detector) { owner=i+1u; break; }
        if (!owner || (area!=Z72_SUBJECT_AF_AUTO && area!=Z72_SUBJECT_AF_WIDE)) return;
    }
    do {
        if (!area && (!(epoch&AREA_MASK) || epoch_bank(epoch)!=bank || owner_at(epoch)!=detector)) return;
    } while (!__atomic_compare_exchange_n(&generation,&epoch,
             ((epoch+EPOCH_STEP)&~(EPOCH_STEP-1u))|(bank*BANK_BIT)|(owner<<PROVIDER_SHIFT)|area,
             0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
#ifdef Z72_BIRD_S4
    if (area && detector->classify) detector=specialists[Z72_SUBJECT_AF_BIRD];
    if (area==Z72_SUBJECT_AF_AUTO && detector && detector->eye && LOAD(detector->eye->auto_hook)==Z72_INLINE_BUSY &&
        z72_host_detect()==Z72_HOST_R5)
        STORE(detector->eye->auto_hook,z72_inline_call_install(&auto_draw_site,(u32)subject_auto_draw));
#endif
}
