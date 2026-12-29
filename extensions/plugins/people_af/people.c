/* SPDX-License-Identifier: MIT */
#include "people.h"
#include "subject_af.h"
#include "subject_af_peer.h"
#include "subject_af_match.h"
#include "diagnostics.h"
#include "subject_af_face.h"
#include "people_twostage_infer.h"

typedef z72_u32 u32;
typedef uint16_t u16;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,v) __atomic_store_n(&(a),(v),__ATOMIC_RELEASE)
#define INC(a) __atomic_add_fetch(&(a),1u,__ATOMIC_RELAXED)

enum {
    FLAG_EYES=0x40u, EYE_WORD=18u, EYE_STRIDE=5u,
    SEARCH_MS=48u, DETAIL_MS=32u, MAX_AGE_MS=180u, PATCH_SIDE=5u, PATCH_BYTES=PATCH_SIDE*PATCH_SIDE
};
enum { SNAPSHOT_IDLE, SNAPSHOT_FILLING, SNAPSHOT_READY, SNAPSHOT_BUSY };
enum { SNAPSHOT_EVENT=1u };
struct people_sample {
    struct face_hit box;
    struct z72_subject_af_roi roi;
    int known_x,known_y;
    u32 epoch,focus,area,tick,is_face,generation,height;
};
struct people_result {
    struct people_sample sample;
    struct eye_pair eyes;
    struct subject_patch seed;
    unsigned valid,raw_mask;
    unsigned char patch[PATCH_BYTES];
};
struct result_slot { u32 busy; struct people_result value; };

/* The native callback never waits. One slot per worker, one writer of AF entries. */
struct people_lane {
    _Alignas(64) unsigned char pixels[FACE_IMAGE_WIDTH*FACE_IMAGE_HEIGHT];
    struct z72_subject_af_task task;
    struct people_sample snapshot;
    u32 event,state,last_tick,last_epoch,last_generation;
    /* The worker publishes into the other slot while the callback checks texture. */
    struct result_slot results[2];
    u32 published;
};
static struct people_lane search,detail;
static u32 local_busy,generation,last_source;
static u32 single_frames,head_runs,peer_hits,head_boxes,eye_boxes;

static int same_mode(const struct people_sample *sample)
{
    return sample->epoch==people_af_enabled_epoch() &&
        z72_face_focus()==sample->focus && z72_face_area(sample->focus,Z72_FACE_PEOPLE)==sample->area;
}

static int current(const struct people_sample *sample)
{
    return sample->generation==LOAD(generation) && same_mode(sample);
}

/* No property calls on the short polling interval. The worker checks the
 * mode before dispatch and publication; the callback checks it on use. */
static int peer_current(u32 epoch)
{
    return people_af_poll_current(search.snapshot.focus,epoch) &&
        z72_subject_af_tick()-search.snapshot.tick<=MAX_AGE_MS;
}

static int box_valid(const struct face_hit *b,u32 height)
{
    return b->width>=16u && b->width<=248u && b->height>=2u && b->height<=252u &&
           b->x<FACE_IMAGE_WIDTH && b->y<height;
}

static int abs_int(int x) { return x<0 ? -x : x; }

static int patch(const unsigned char *frame,const struct face_hit *box,u32 height,unsigned char *output)
{
    int w=face_clamp(box->width,12,40),h=face_clamp(box->height,12,40);
    int left=face_clamp((int)box->x-w/2,0,FACE_IMAGE_WIDTH-w-1);
    int top=face_clamp((int)box->y-h/2,0,(int)height-h-1);
    int low=255,high=0;
    for (unsigned y=0;y<PATCH_SIDE;++y) {
        const unsigned char *row=frame+(top+(2*y+1)*h/(2*PATCH_SIDE))*FACE_IMAGE_WIDTH+left;
        for (unsigned x=0;x<PATCH_SIDE;++x) {
            unsigned at=(2*x+1)*w/(2*PATCH_SIDE);
            int value=(row[at]+row[at+1]+row[at+FACE_IMAGE_WIDTH]+row[at+1+FACE_IMAGE_WIDTH]+2)>>2;
            *output++=(unsigned char)value;
            if (value<low) low=value;
            if (value>high) high=value;
        }
    }
    return high-low>=20;
}

static int same_patch(const unsigned char *image,const struct people_result *result,const struct face_hit *box)
{
    unsigned char probe[PATCH_BYTES];
    if (!patch(image,box,result->sample.height,probe)) return 0;
    unsigned error=0;
    for (unsigned i=0;i<PATCH_BYTES;++i) error+=abs_int((int)probe[i]-result->patch[i]);
    return error<=12*PATCH_BYTES;
}

static void seed_head(const unsigned char *pixels,struct people_result *result)
{
    const struct face_hit *box=&result->sample.box;
    struct subject_patch *seed=&result->seed;
    seed->x=(int)box->x;
    seed->y=(int)box->y;
    seed->side=face_clamp(box->width,16,40);
    const struct subject_plane plane={pixels,FACE_IMAGE_WIDTH,result->sample.height};
    if (!subject_patch_sample_in(&plane,seed->x,seed->y,seed->side,seed->pixels)) seed->side=0;
}

static int clamp_box(int x,int y,struct face_hit *box,u32 height)
{
    if (x<0 || x>=FACE_IMAGE_WIDTH || y<0 || (u32)y>=height) return 0;
    unsigned ux=(unsigned)x,uy=(unsigned)y;
    unsigned max_w=2u*(ux<FACE_IMAGE_WIDTH-1u-ux ? ux : FACE_IMAGE_WIDTH-1u-ux);
    unsigned max_h=2u*(uy<height-1u-uy ? uy : height-1u-uy);
    if (box->width>max_w) box->width=max_w;
    if (box->height>max_h) box->height=max_h;
    box->x=ux;
    box->y=uy;
    return box_valid(box,height);
}

static int locate(const unsigned char *image,const struct people_result *result,const struct people_sample *sample,
                  struct face_hit *box,int *dx,int *dy)
{
    const struct people_sample *from=&result->sample;
    struct subject_patch_match m;
    *box=from->box;
    if (sample->is_face) {
        /* Match at the new native centre, but sample with the original dimensions. */
        const struct face_hit *native=&sample->box;
        int tolerance=(int)native->width/8;
        *dx=(int)native->x-(int)box->x;
        *dy=(int)native->y-(int)box->y;
        if (abs_int(*dx)>tolerance || abs_int(*dy)>tolerance ||
            abs_int((int)box->width-(int)native->width)>tolerance ||
            abs_int((int)box->height-(int)native->height)>(int)native->height/8) return 0;
        box->x=native->x;
        box->y=native->y;
        if (!same_patch(image,result,box)) return 0;
        *box=*native;
        return 1;
    }
    const struct subject_patch *seed=&result->seed;
    int wide=from->area==Z72_SUBJECT_AF_WIDE;
    if (!wide && same_patch(image,result,box)) return 1;
    const struct subject_plane plane={image,FACE_IMAGE_WIDTH,sample->height};
    if (!seed->side || !subject_patch_track_in(&plane,seed,0,0,0,wide ? 8 : 4,&m))
        return wide && same_patch(image,result,box);
    if (!clamp_box(m.x,m.y,box,sample->height) || !z72_subject_af_contains(&from->roi,box->x,box->y)) return 0;
    *dx=m.x-seed->x;
    *dy=m.y-seed->y;
    return wide || same_patch(image,result,box);
}

struct portrait_duration { u32 runs,total,max; };
static struct portrait_duration detection,localization;
static u32 local_frames;

static void record_duration(struct portrait_duration *duration,u32 elapsed)
{
    INC(duration->runs);
    STORE(duration->total,LOAD(duration->total)+elapsed);
    if (elapsed>LOAD(duration->max)) STORE(duration->max,elapsed);
}

/* Sample raw luma to compute the two-tier low-light gain curve. */
static unsigned portrait_scene_mean(const unsigned char *raw,u32 height)
{
    unsigned sum=0;
    for (unsigned y=8;y<height;y+=16)
        for (unsigned x=8;x<384;x+=16) sum+=raw[y*384+x];
    return z72_subject_af_div(sum,24u*((height+7u)/16u));
}

static unsigned portrait_gain(unsigned mean)
{
    if (!mean || mean>=80u) return 256u;
    if (mean<=29u) {
        unsigned gain=z72_subject_af_div(96u*256u,mean);
        return gain>1280u ? 1280u : gain;
    }
    return z72_subject_af_div(80u*256u,mean);
}

static void portrait_curve(unsigned char *curve,unsigned gain)
{
    /* Keep the top of the curve monotone so bright faces retain detail. */
    unsigned knee=z72_subject_af_div(192u*256u,gain);
    unsigned slope=z72_subject_af_div(63u*65536u,255u-knee);
    for (unsigned i=0;i<256;++i)
        curve[i]=i<=knee ? (i*gain+128)>>8 : 192+(((i-knee)*slope+32768)>>16);
}

static const unsigned char *portrait_input(const unsigned char *raw,const unsigned char *curve)
{
    static _Alignas(64) unsigned char corrected[384*256];
    if (!curve) return raw;
    for (unsigned i=0;i<sizeof(corrected);++i) corrected[i]=curve[raw[i]];
    return corrected;
}

/* S1 and S2 share one local workspace. Never hold it during a peer wait. */
static int claim_local(void)
{
    return !__atomic_exchange_n(&local_busy,1,__ATOMIC_ACQUIRE);
}

#ifdef Z72_BIRD_S4
static unsigned unpack_eyes(const struct z72_subject_af_work *work,struct eye_pair *eyes)
{
    eyes->p[0]=(struct eye_point){(int)(work->rows&0x3ffu),(int)((work->rows>>10u)&0x1ffu),0};
    eyes->p[1]=(struct eye_point){(int)(work->assisted&0x3ffu),(int)((work->assisted>>10u)&0x1ffu),0};
    return work->target&3u;
}

static int eye_current(u32 epoch)
{
    const struct people_sample *sample=detail.task.started ? &detail.snapshot : &search.snapshot;
    return people_af_poll_current(sample->focus,epoch) && sample->generation==LOAD(generation) &&
        z72_subject_af_tick()-sample->tick<=MAX_AGE_MS;
}
#endif

static int localize(struct people_result *next,const unsigned char *pixels,const unsigned char *lut)
{
    struct people_sample *job=&next->sample;
    const struct face_hit *box=&job->box;
    int side=people_ts_box_to_side((int)box->width,(int)box->height,0);
#ifdef Z72_BIRD_S4
    /* Each worker keeps its crop on its own stack until the request returns.
     * Neither preparing a crop nor waiting on the peer owns the S1/S2 union. */
    struct z72_people_eye_input input;
    unsigned char *crop=input.pixels;
#else
    unsigned char crop[48*48];
#endif
    people_ts_crop_roi_48(pixels,(int)box->x,(int)box->y,side,crop,lut);
#ifdef Z72_BIRD_S4
    if (job->is_face) {
        input.x=box->x;
        input.y=box->y;
        input.width=box->width;
        input.height=box->height;
        struct z72_subject_af_work reply;
        enum z72_eye_route route=z72_people_eye_try(&input,&job->roi,job->epoch,eye_current,&reply);
        if (route==Z72_EYE_CANCELLED) return 0;
        if (route==Z72_EYE_PEER) {
            next->raw_mask=unpack_eyes(&reply,&next->eyes);
            return 1;
        }
        if (!eye_current(job->epoch)) return 0;
    }
#endif
    if (!claim_local()) return 0;
    next->raw_mask=people_ts_crop_eyes(crop,box,&next->eyes);
    STORE(local_busy,0);
    return 1;
}

static int find_person(struct people_sample *job,const unsigned char *input,
                       struct eye_pair *eyes,unsigned *eye_mask,int *have_eyes)
{
    struct z72_subject_af_hit hit;
    *have_eyes=0;
    *eye_mask=0;
    INC(head_runs);
    int found=z72_subject_af_peer_infer(Z72_SUBJECT_AF_PEOPLE,input,&job->roi,job->epoch,peer_current,&hit);
    if (found<0) {
        if (!current(job) || !claim_local()) return 0;
        INC(local_frames);
        *have_eyes=1;
        int ok=people_twostage_detect(input,&job->roi,&job->box,eyes,eye_mask);
        STORE(local_busy,0);
        return ok;
    }
    if (!found) return 0;
    struct z72_subject_af_box r;
    if (!z72_subject_af_make_box(&hit,FACE_IMAGE_WIDTH,FACE_IMAGE_HEIGHT,&r)) return 0;
    job->box=(struct face_hit){r.x,r.y,r.width,r.height,0};
    INC(peer_hits);
#ifdef Z72_BIRD_S4
    const struct z72_subject_af_work *work=z72_subject_af_people_work();
    if (work->tag==PEOPLE_TS_TAG) {
        *eye_mask=unpack_eyes(work,eyes);
        *have_eyes=1;
    }
#endif
    return 1;
}

static void portrait_refresh(struct people_result *next,const unsigned char *pixels)
{
    struct people_sample *job=&next->sample;
    unsigned gain=portrait_gain(portrait_scene_mean(pixels,job->height));
    unsigned char curve[256];
    if (gain!=256u) portrait_curve(curve,gain);
    const unsigned char *lut=gain==256u ? 0 : curve;
    const unsigned char *input=pixels;
    int have_eyes=0;
    if (!job->is_face) {
        input=portrait_input(pixels,lut);
        u32 start=z72_subject_af_tick();
        int found=find_person(job,input,&next->eyes,&next->raw_mask,&have_eyes);
        record_duration(&detection,z72_subject_af_tick()-start);
        if (!found || z72_subject_af_tick()-job->tick>MAX_AGE_MS) return;
    }
    struct face_hit *box=&job->box;
    if (!box_valid(box,job->height) || !z72_subject_af_contains(&job->roi,box->x,box->y) ||
        (job->height!=FACE_IMAGE_HEIGHT && !job->is_face && !clamp_box(box->x,box->y,box,job->height)) ||
        !patch(pixels,box,job->height,next->patch)) return;
    if (!have_eyes) {
        u32 start=z72_subject_af_tick();
        if (!localize(next,input,job->is_face ? lut : 0)) return;
        record_duration(&localization,z72_subject_af_tick()-start);
    }
    if (job->is_face) {
        next->valid=people_twostage_filter_known(&next->eyes,next->raw_mask,(int)box->width,
                                                 job->known_x,job->known_y)!=0;
    } else {
        next->valid=1;
        seed_head(pixels,next);
    }
}

static void refresh_stats(struct z72_diagnostic_log *log)
{
    z72_diagnostics_text(log,"model","people_twostage");
    z72_diagnostics_u32(log,"local_runs",LOAD(local_frames));
    u32 n=LOAD(detection.runs);
    z72_diagnostics_u32(log,"detect_avg_ms",n ? z72_subject_af_div(LOAD(detection.total),n) : 0);
    z72_diagnostics_u32(log,"detect_max_ms",LOAD(detection.max));
    n=LOAD(localization.runs);
    z72_diagnostics_u32(log,"eye_runs",n);
    z72_diagnostics_u32(log,"eye_avg_ms",n ? z72_subject_af_div(LOAD(localization.total),n) : 0);
    z72_diagnostics_u32(log,"eye_max_ms",LOAD(localization.max));
}

static void publish(struct people_lane *lane,const struct people_result *next)
{
    const struct people_sample *job=&next->sample;
    /* Only the eyes of a full-frame result may cross one transition to a
     * native face. The callback still checks the current box and texture. */
    u32 changes=LOAD(generation)-job->generation;
    if (changes && (changes!=1u || job->is_face || !next->raw_mask)) return;
    u32 index=LOAD(lane->published)^1u;
    struct result_slot *slot=&lane->results[index];
    if (__atomic_exchange_n(&slot->busy,1,__ATOMIC_ACQUIRE)) return;
    CALL(0x10360f44u,void,void *,const void *,u32)(&slot->value,next,sizeof(*next));
    STORE(slot->busy,0);
    STORE(lane->published,index);
}

static void worker(struct people_lane *lane)
{
    for (;;) {
        if ((int)lane->event>0 &&
            CALL(0x10361117u,int,u32 *,u32,u32 *,u32)(&lane->event,SNAPSHOT_EVENT,0,UINT32_MAX)) {
            CALL(0x103610d3u,void,u32 *,u32)(&lane->event,SNAPSHOT_EVENT);
        } else {
            CALL(0x103dc539u,void,u32)(people_af_enabled_epoch() ? 5u : 60u);
        }
        u32 state=SNAPSHOT_READY;
        if (!__atomic_compare_exchange_n(&lane->state,&state,SNAPSHOT_BUSY,0,
                                         __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) continue;
        struct people_result next={0};
        next.sample=lane->snapshot;
        struct people_sample *job=&next.sample;
        if (current(job) && z72_subject_af_tick()-job->tick<=MAX_AGE_MS)
            portrait_refresh(&next,lane->pixels);
        if (z72_subject_af_tick()-job->tick<=MAX_AGE_MS && same_mode(job)) publish(lane,&next);
        STORE(lane->state,SNAPSHOT_IDLE);
    }
}

static void search_worker(void *unused) { (void)unused; worker(&search); }
static void eye_worker(void *unused) { (void)unused; worker(&detail); }

static void capture(const unsigned char *image,const struct people_sample *sample)
{
    struct people_lane *lane=sample->is_face && detail.task.started ? &detail : &search;
    u32 expected=SNAPSHOT_IDLE;
    if (!__atomic_compare_exchange_n(&lane->state,&expected,SNAPSHOT_FILLING,0,
                                     __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return;
    u32 interval=sample->is_face ? DETAIL_MS : SEARCH_MS;
    if (lane->last_epoch==sample->epoch && lane->last_generation==sample->generation &&
        sample->tick-lane->last_tick<interval) {
        STORE(lane->state,SNAPSHOT_IDLE);
        return;
    }
    lane->last_epoch=sample->epoch;
    lane->last_generation=sample->generation;
    lane->last_tick=sample->tick;
    CALL(0x10360f44u,void,void *,const void *,u32)(&lane->snapshot,sample,sizeof(*sample));
    z72_face_copy_luma(lane->pixels,image,sample->height);
    STORE(lane->state,SNAPSHOT_READY);
    if ((int)lane->event>0)
        CALL(0x103610cdu,void,u32 *,u32)(&lane->event,SNAPSHOT_EVENT);
}

static int has_eye(const volatile u16 *eye) { return eye[2]!=0 && eye[3]!=0; }

static u32 write_eyes(volatile u16 *entry,const struct eye_pair *eyes,u32 mask,u32 width,
                      const struct z72_subject_af_roi *roi,u32 height)
{
    u32 added=0;
    for (unsigned i=0;i<2;++i) {
        if (!(mask&(1u<<i))) continue;
        volatile u16 *out=entry+EYE_WORD+i*EYE_STRIDE;
        if (has_eye(out)) {
            out=entry+EYE_WORD+(1u-i)*EYE_STRIDE;
            if (has_eye(out)) continue;
        }
        const struct eye_point *point=&eyes->p[i];
        if (!z72_subject_af_contains(roi,point->x,point->y)) continue;
        u32 side=(u32)face_clamp((int)(width*22u+50u)/100,4,28);
        unsigned edge_x=point->x<192 ? (unsigned)point->x : 383u-point->x;
        unsigned y=(unsigned)point->y;
        unsigned edge_y=y<height/2u ? y : height-1u-y;
        unsigned max_side=2u*(edge_x<edge_y ? edge_x : edge_y);
        if (side>max_side) side=max_side;
        if (side<4u) continue;
        out[0]=(u16)point->x; out[1]=(u16)point->y;
        out[2]=(u16)side; out[3]=(u16)side; out[4]=650u;
        ++added;
    }
    return added;
}

static int same_roi(const struct z72_subject_af_roi *a,const struct z72_subject_af_roi *b)
{
    return a->left==b->left && a->top==b->top && a->right==b->right && a->bottom==b->bottom;
}

static struct result_slot *acquire_result(struct people_lane *lane)
{
    u32 index=LOAD(lane->published);
    struct result_slot *slot=&lane->results[index];
    if (__atomic_exchange_n(&slot->busy,1,__ATOMIC_ACQUIRE)) return 0;
    if (index==LOAD(lane->published)) return slot;
    STORE(slot->busy,0);
    return 0;
}

static void apply(u32 job,const unsigned char *image,const struct people_sample *sample,int eye_stage)
{
    int native=sample->is_face;
    struct result_slot *slot=acquire_result(native && detail.task.started ? &detail : &search);
    if (!slot) return;
    /* Prefer the dedicated eye worker, even for a negative decision. Only
     * bridge the gap until its first result for this native face arrives. */
    if (native && detail.task.started && slot->value.sample.generation!=sample->generation) {
        STORE(slot->busy,0);
        slot=acquire_result(&search);
        if (!slot) return;
    }
    const struct people_result *result=&slot->value;
    const struct people_sample *from=&result->sample;
    u32 age=sample->tick-from->tick;
    int handoff=native && !from->is_face;
    struct face_hit box;
    int dx=0,dy=0;
    if (!result->valid || age>MAX_AGE_MS || from->epoch!=sample->epoch || from->focus!=sample->focus ||
        from->area!=sample->area || from->height!=sample->height || !same_roi(&from->roi,&sample->roi) ||
        (handoff ? (sample->generation-from->generation!=1u || !result->raw_mask) :
                   (from->generation!=sample->generation || from->is_face!=sample->is_face)) ||
        people_af_enabled_epoch()!=sample->epoch || sample->focus!=z72_face_focus()) goto done;
    if (!locate(image,result,sample,&box,&dx,&dy)) goto done;
    volatile u16 *entry=(volatile u16 *)(job+Z72_FACE_ENTRIES);
    if (!native) {
        z72_face_write(job,(int)box.x,(int)box.y,box.width,box.height);
        INC(head_boxes);
    }
    if (!eye_stage) goto finish;
    struct eye_pair eyes=result->eyes;
    unsigned mask=result->raw_mask;
    int hw=((int)box.width-1)>>1,hh=((int)box.height-1)>>1;
    for (unsigned i=0;i<2;++i) {
        eyes.p[i].x+=dx;
        eyes.p[i].y+=dy;
        if ((mask&(1u<<i)) &&
            (abs_int(eyes.p[i].x-(int)box.x)>hw || abs_int(eyes.p[i].y-(int)box.y)>hh))
            mask&=~(1u<<i);
    }
    if (native) {
        if (sample->known_x<0 && from->known_x>=0) goto finish;
        mask=people_twostage_filter_known(&eyes,mask,(int)box.width,sample->known_x,sample->known_y);
    }
    if (write_eyes(entry,&eyes,mask,box.width,&sample->roi,sample->height)) {
        INC(eye_boxes);
        if (mask!=3 && sample->known_x<0) INC(single_frames);
    }
finish:
    if (!native) WORD(job+Z72_FACE_COUNT)=1;
done:
    STORE(slot->busy,0);
}

static void people_supplement(u32 job,u32 focus,u32 area)
{
    u32 epoch=people_af_enabled_epoch();
    if (!epoch) return;
    u32 kind=WORD(WORD(job+0x0cu)+4u);
    if (kind!=0x200u && kind!=0x203u) return;
    u32 faces=WORD(job+Z72_FACE_COUNT);
    if (faces!=last_source) {
        last_source=faces;
        __atomic_add_fetch(&generation,1u,__ATOMIC_RELEASE);
    }
    if (faces>1) return;
    int eye_stage=(BYTE(job+0x1cu)&FLAG_EYES)!=0;
    struct people_sample sample={.epoch=epoch,.focus=focus,.area=area,
                                 .generation=LOAD(generation),
                                 .tick=z72_subject_af_tick(),.is_face=faces,.known_x=-1,.known_y=-1};
    const unsigned char *image=z72_face_input(job,focus,area,&sample.roi,&sample.height);
    if (!image) return;
    if (faces) {
        if (!eye_stage) return;
        const volatile u16 *entry=(const volatile u16 *)(job+Z72_FACE_ENTRIES);
        const volatile u16 *first=entry+EYE_WORD,*second=first+EYE_STRIDE;
        if ((entry[4]&255u) || (has_eye(first) && has_eye(second))) return;
        sample.box=(struct face_hit){entry[0],entry[1],entry[2],entry[3],0};
        if (!box_valid(&sample.box,sample.height) || !z72_subject_af_contains(&sample.roi,sample.box.x,sample.box.y)) return;
        if (has_eye(first) || has_eye(second)) {
            const volatile u16 *known=has_eye(first) ? first : second;
            sample.known_x=known[0]; sample.known_y=known[1];
        }
    }
    apply(job,image,&sample,eye_stage);
    capture(image,&sample);
}

int people_af_ready(void)
{
    return z72_face_stage_ready(Z72_FACE_PEOPLE);
}

void people_af_install(void)
{
    CALL(0x10361083u,void,u32 *)(&search.event);
    if (!z72_subject_af_start_task(&search.task,2u,search_worker)) return;
    CALL(0x10361083u,void,u32 *)(&detail.event);
    z72_subject_af_start_task(&detail.task,2u,eye_worker);
    z72_face_stage_register(Z72_FACE_PEOPLE,people_supplement);
}

static void collect(struct z72_diagnostic_log *log)
{
    refresh_stats(log);
    z72_diagnostics_u32(log,"enabled",!!people_af_enabled_epoch());
    z72_diagnostics_u32(log,"worker",LOAD(search.task.started));
    z72_diagnostics_u32(log,"eye_worker",LOAD(detail.task.started));
    z72_diagnostics_u32(log,"head_runs",LOAD(head_runs));
    z72_diagnostics_u32(log,"peer_hits",LOAD(peer_hits));
    z72_diagnostics_u32(log,"head_frames",LOAD(head_boxes));
    z72_diagnostics_u32(log,"single_frames",LOAD(single_frames));
    z72_diagnostics_u32(log,"eye_frames",LOAD(eye_boxes));
}

const struct z72_diagnostics_source people_af_diagnostics={ "people_af", collect };
