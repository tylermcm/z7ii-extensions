/* SPDX-License-Identifier: MIT */
#include "people.h"
#include "subject_af.h"
#include "subject_af_match.h"
#include "diagnostics.h"
#include "people_af_frame.h"
#include "head_eyes.h"

typedef z72_u32 u32;
typedef uint16_t u16;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define HALF(a) (*(const volatile u16 *)(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,v) __atomic_store_n(&(a),(v),__ATOMIC_RELEASE)
#define INC(a) __atomic_add_fetch(&(a),1u,__ATOMIC_RELAXED)

enum {
    /* C 1.70: descriptor +8 -> matrix[0] -> task +0x14 -> stages[2].execute (+0x20). */
    NATIVE_STAGE=0x10271bd5u, SLOT_200=0xb186b1acu, SLOT_203=0xb186bdacu,
    FRAME_OWNER=0xb25ef020u, FLAG_EYES=0x40u,
    RECORD_WORDS=28u, EYE_WORD=18u, EYE_STRIDE=5u,
    CAPTURE_MS=65u, MAX_AGE_MS=180u, PATCH_SIDE=5u, PATCH_BYTES=PATCH_SIDE*PATCH_SIDE,
    NATIVE_PEOPLE=1u
};
enum { SNAPSHOT_IDLE, SNAPSHOT_FILLING, SNAPSHOT_READY, SNAPSHOT_BUSY };
struct people_sample {
    struct face_hit box;
    struct z72_subject_af_roi roi;
    int known_x,known_y;
    u32 epoch,focus,area,tick,is_face;
};
struct people_result {
    struct people_sample sample;
    struct eye_pair eyes;
    unsigned valid,mask;
    unsigned char patch[PATCH_BYTES];
};

/* The recognition task is the sole producer. It never waits for inference. */
static _Alignas(64) unsigned char pixels[FACE_IMAGE_WIDTH*FACE_IMAGE_HEIGHT];
static struct people_sample snapshot;
static struct people_result recent;
/* Protected by result_lock. The seed always belongs to the original detection. */
static struct subject_patch wide_seed;
static struct z72_subject_af_task task;
static u32 snapshot_state,result_lock,last_tick,last_epoch;
static u32 single_frames,head_runs,peer_hits,head_boxes,eye_boxes;

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }

static u32 people_area(u32 focus)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if (WORD(0xb25519b8u) || (menu>=1u && menu<=3u) || (playback>=1u && playback<=3u) ||
        !z72_subject_af_focus_supported(focus)) return 0;
    u32 area=property(Z72_SUBJECT_AF_AREA);
    if (area!=Z72_SUBJECT_AF_AUTO && area!=Z72_SUBJECT_AF_WIDE) return 0;
    u32 subject=property(area==Z72_SUBJECT_AF_WIDE ? Z72_SUBJECT_AF_WIDE_SUBJECT : Z72_SUBJECT_AF_AUTO_SUBJECT);
    return subject==NATIVE_PEOPLE && !z72_subject_af_custom_mode() ? area : 0;
}

static int current(u32 epoch)
{
    u32 focus=property(Z72_SUBJECT_AF_FOCUS);
    return epoch==people_af_enabled_epoch() && epoch && focus==snapshot.focus &&
        people_area(focus)==snapshot.area;
}

static int box_valid(const struct face_hit *b)
{
    return b->width>=16u && b->width<=128u && b->height>=2u && b->height<=192u &&
           b->x<FACE_IMAGE_WIDTH && b->y<FACE_IMAGE_HEIGHT;
}

static int abs_int(int x) { return x<0 ? -x : x; }

static int patch(const unsigned char *frame,const struct face_hit *box,unsigned char *output)
{
    int w=face_clamp(box->width,12,40),h=face_clamp(box->height,12,40);
    int left=(int)box->x-w/2,top=(int)box->y-h/2;
    if (left<0 || top<0 || left+w>=FACE_IMAGE_WIDTH || top+h>=FACE_IMAGE_HEIGHT) return 0;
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

static int same_patch(const unsigned char *image,const struct people_result *result)
{
    unsigned char probe[PATCH_BYTES];
    if (!patch(image,&result->sample.box,probe)) return 0;
    unsigned error=0;
    for (unsigned i=0;i<PATCH_BYTES;++i) error+=abs_int((int)probe[i]-result->patch[i]);
    return error<=12*PATCH_BYTES;
}

static void seed_wide(const struct face_hit *box)
{
    wide_seed.x=(int)box->x;
    wide_seed.y=(int)box->y;
    wide_seed.side=face_clamp(box->width,16,40);
    if (!subject_patch_sample(pixels,wide_seed.x,wide_seed.y,wide_seed.side,wide_seed.pixels))
        wide_seed.side=0;
}

static int locate(const unsigned char *image,const struct people_result *result,int *dx,int *dy)
{
    const struct people_sample *from=&result->sample;
    struct subject_patch_match m;
    /* The camera owns the position of a native face. Only shift supplemental boxes. */
    if (from->is_face || from->area!=Z72_SUBJECT_AF_WIDE || !wide_seed.side ||
        !subject_patch_track(image,&wide_seed,0,0,0,8,&m)) return same_patch(image,result);
    unsigned x=m.x,y=m.y;
    const struct face_hit *box=&from->box;
    if (!z72_subject_af_contains(&from->roi,x,y) ||
        x<box->width/2 || x+box->width/2>=FACE_IMAGE_WIDTH ||
        y<box->height/2 || y+box->height/2>=FACE_IMAGE_HEIGHT) return 0;
    *dx=m.x-wide_seed.x;
    *dy=m.y-wide_seed.y;
    return 1;
}

struct portrait_duration { u32 runs,total,max; };
static struct portrait_duration detection,localization;
static u32 dual_frames,face_supplements,local_frames;
static u32 joint_rows_total,joint_assisted;

static void measure(struct portrait_duration *duration,u32 start)
{
    u32 elapsed=z72_subject_af_tick()-start;
    INC(duration->runs);
    STORE(duration->total,LOAD(duration->total)+elapsed);
    if (elapsed>LOAD(duration->max)) STORE(duration->max,elapsed);
}

/* Worker-private preprocessing. Keep the raw snapshot for motion checks. */
static unsigned portrait_gain(const unsigned char *raw)
{
    unsigned sum=0;
    for (unsigned y=8;y<256;y+=16)
        for (unsigned x=8;x<384;x+=16) sum+=raw[y*384+x];
    unsigned mean=sum/384u;
    if (mean>=80 || !mean) return 256;
    return mean<=26 ? 768 : z72_subject_af_div(80u*256u,mean);
}

static const unsigned char *portrait_input(const unsigned char *raw,unsigned gain)
{
    static _Alignas(64) unsigned char corrected[384*256];
    if (gain==256) return raw;
    unsigned char curve[256];
    /* Keep the top of the curve monotone so bright faces retain detail. */
    unsigned knee=z72_subject_af_div(192u*256u,gain);
    unsigned slope=z72_subject_af_div(63u*65536u,255u-knee);
    for (unsigned i=0;i<256;++i)
        curve[i]=i<=knee ? (i*gain+128)>>8 : 192+(((i-knee)*slope+32768)>>16);
    for (unsigned i=0;i<sizeof(corrected);++i) corrected[i]=curve[raw[i]];
    return corrected;
}

static unsigned find_person(struct people_sample *job,const unsigned char *input)
{
    struct z72_subject_af_hit hit;
    INC(head_runs);
    int found=z72_subject_af_peer_infer(Z72_SUBJECT_AF_PEOPLE,input,&job->roi,job->epoch,current,&hit);
    if (found<0) {
        INC(local_frames);
        return current(job->epoch) ? joint_detect(input,&job->roi,&job->box) : 0;
    }
    unsigned source=PORTRAIT_HEAD;
#ifdef Z72_BIRD_S4
    const struct z72_subject_af_work *work=z72_subject_af_people_work();
    if (work->tag==PORTRAIT_TAG && work->assisted<=work->rows) {
        STORE(joint_rows_total,LOAD(joint_rows_total)+work->rows);
        STORE(joint_assisted,LOAD(joint_assisted)+work->assisted);
        if (work->core_mask==3 && work->assisted && work->assisted<work->rows) INC(dual_frames);
    }
    if (work->tag==PORTRAIT_TAG) source=work->target;
#endif
    if (!found) return 0;
    struct z72_subject_af_box r;
    if (!z72_subject_af_make_box(&hit,FACE_IMAGE_WIDTH,FACE_IMAGE_HEIGHT,&r)) return 0;
    job->box=(struct face_hit){r.x,r.y,r.width,r.height,0};
    INC(peer_hits);
    return source;
}

static void portrait_refresh(struct people_result *next)
{
    struct people_sample *job=&next->sample;
    unsigned source=0;
    const unsigned char *input=pixels;
    if (!job->is_face) {
        u32 start=z72_subject_af_tick();
        input=portrait_input(pixels,portrait_gain(pixels));
        source=find_person(job,input);
        measure(&detection,start);
        if (!source || !current(job->epoch) || z72_subject_af_tick()-job->tick>MAX_AGE_MS) return;
    }
    struct face_hit *box=&job->box;
    if (!box_valid(box) || !z72_subject_af_contains(&job->roi,box->x,box->y) ||
        !patch(pixels,box,next->patch)) return;
    u32 start=z72_subject_af_tick();
    if (source==PORTRAIT_HEAD) {
        next->mask=portrait_head_eyes(input,box,&next->eyes);
        next->valid=1;
    } else {
        portrait_eyes(input,box->x,box->y,box->width,&next->eyes);
        next->mask=portrait_add(&next->eyes,box->width,job->known_x,job->known_y);
        if (source==PORTRAIT_FACE_CHECK && next->eyes.p[0].score<128 && next->eyes.p[1].score<128)
            next->mask=0;
        if (job->known_x<0 && (next->mask || source!=PORTRAIT_FACE_CHECK))
            next->mask=portrait_confirm(input,box->x,box->y,box->width,&next->eyes,next->mask);
        if (job->is_face) next->valid=next->mask!=0;
        else {
            next->valid=source==PORTRAIT_FACE || (source==PORTRAIT_FACE_CHECK && next->mask==3);
            if (next->valid) INC(face_supplements);
        }
    }
    measure(&localization,start);
}

static void refresh_stats(struct z72_diagnostic_log *log)
{
    z72_diagnostics_text(log,"model","portrait_fpn16_hh");
    z72_diagnostics_u32(log,"slave_rows",LOAD(joint_rows_total));
    z72_diagnostics_u32(log,"slave_assist_rows",LOAD(joint_assisted));
    z72_diagnostics_u32(log,"slave_dual_runs",LOAD(dual_frames));
    z72_diagnostics_u32(log,"local_runs",LOAD(local_frames));
    z72_diagnostics_u32(log,"face_candidates",LOAD(face_supplements));
    u32 n=LOAD(detection.runs);
    z72_diagnostics_u32(log,"detect_avg_ms",n ? z72_subject_af_div(LOAD(detection.total),n) : 0);
    z72_diagnostics_u32(log,"detect_max_ms",LOAD(detection.max));
    n=LOAD(localization.runs);
    z72_diagnostics_u32(log,"eye_runs",n);
    z72_diagnostics_u32(log,"eye_avg_ms",n ? z72_subject_af_div(LOAD(localization.total),n) : 0);
    z72_diagnostics_u32(log,"eye_max_ms",LOAD(localization.max));
}

static void people_worker(void *unused)
{
    (void)unused;
    for (;;) {
        u32 state=SNAPSHOT_READY;
        if (__atomic_compare_exchange_n(&snapshot_state,&state,SNAPSHOT_BUSY,0,
                                        __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
            struct people_result next={0};
            next.sample=snapshot;
            struct people_sample *job=&next.sample;
            if (current(job->epoch) && z72_subject_af_tick()-job->tick<=MAX_AGE_MS) {
                portrait_refresh(&next);
                if (current(job->epoch) && !__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) {
                    if (next.valid && !job->is_face && job->area==Z72_SUBJECT_AF_WIDE) seed_wide(&job->box);
                    CALL(0x10360f44u,void,void *,const void *,u32)(&recent,&next,sizeof(recent));
                    STORE(result_lock,0);
                }
            }
            STORE(snapshot_state,SNAPSHOT_IDLE);
        }
        CALL(0x103dc539u,void,u32)(people_af_enabled_epoch() ? 5u : 60u);
    }
}

static void capture(const unsigned char *image,const struct people_sample *sample)
{
    u32 expected=SNAPSHOT_IDLE;
    if (!__atomic_compare_exchange_n(&snapshot_state,&expected,SNAPSHOT_FILLING,0,
                                     __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return;
    if (last_epoch==sample->epoch && sample->tick-last_tick<CAPTURE_MS) {
        STORE(snapshot_state,SNAPSHOT_IDLE);
        return;
    }
    last_epoch=sample->epoch;
    last_tick=sample->tick;
    CALL(0x10360f44u,void,void *,const void *,u32)(&snapshot,sample,sizeof(snapshot));
    CALL(0x10360f44u,void,void *,const void *,u32)(pixels,image,sizeof(pixels));
    STORE(snapshot_state,SNAPSHOT_READY);
}

static int has_eye(const volatile u16 *eye) { return eye[2]!=0 && eye[3]!=0; }

static u32 write_eyes(volatile u16 *entry,const struct eye_pair *eyes,u32 mask,u32 width,
                      const struct z72_subject_af_roi *roi)
{
    u32 added=0;
    for (unsigned i=0;i<2;++i) {
        volatile u16 *out=entry+EYE_WORD+i*EYE_STRIDE;
        if (!(mask&(1u<<i)) || has_eye(out)) continue;
        const struct eye_point *point=&eyes->p[i];
        if (!z72_subject_af_contains(roi,point->x,point->y)) continue;
        u32 side=(u32)face_clamp((int)(width*22u+50u)/100,4,28);
        unsigned edge_x=point->x<192 ? (unsigned)point->x : 383u-point->x;
        unsigned edge_y=point->y<128 ? (unsigned)point->y : 255u-point->y;
        if (side/2>edge_x || side/2>edge_y) continue;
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

static void apply(u32 job,const unsigned char *image,const struct people_sample *sample,int eye_stage)
{
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return;
    const struct people_result *result=&recent;
    const struct people_sample *from=&result->sample;
    int dx=0,dy=0;
    if (!result->valid || from->epoch!=sample->epoch || from->focus!=sample->focus ||
        from->area!=sample->area || !same_roi(&from->roi,&sample->roi) ||
        from->is_face!=sample->is_face || sample->tick-from->tick>MAX_AGE_MS ||
        !locate(image,result,&dx,&dy) || people_af_enabled_epoch()!=sample->epoch) {
        STORE(result_lock,0);
        return;
    }
    volatile u16 *entry=(volatile u16 *)(job+0x1c8u);
    unsigned mask=0,width=from->box.width;
    if (sample->is_face) {
        const struct face_hit *a=&from->box,*b=&sample->box;
        int tolerance=(int)b->width/8;
        if (eye_stage && abs_int((int)a->x-(int)b->x)<=tolerance &&
            abs_int((int)a->y-(int)b->y)<=tolerance && abs_int((int)a->width-(int)b->width)<=tolerance)
            mask=sample->known_x<0 ? (from->known_x<0 ? result->mask : 0) :
                portrait_add(&result->eyes,b->width,sample->known_x,sample->known_y);
        width=b->width;
    } else {
        for (unsigned i=0;i<RECORD_WORDS;++i) entry[i]=0;
        entry[0]=(u16)((int)from->box.x+dx); entry[1]=(u16)((int)from->box.y+dy);
        entry[2]=(u16)from->box.width; entry[3]=(u16)from->box.height;
        entry[6]=1000u; entry[7]=1; entry[8]=1;
        INC(head_boxes);
        if (eye_stage) mask=result->mask;
    }
    struct eye_pair eyes=result->eyes;
    for (unsigned i=0;i<2;++i) {
        eyes.p[i].x+=dx;
        eyes.p[i].y+=dy;
    }
    if (write_eyes(entry,&eyes,mask,width,&sample->roi)) {
        INC(eye_boxes);
        if (mask!=3 && sample->known_x<0) INC(single_frames);
    }
    if (!sample->is_face) WORD(job+0x1c4u)=1;
    STORE(result_lock,0);
}

static u32 people_stage(u32 job)
{
    u32 native=CALL(NATIVE_STAGE,u32,u32)(job);
    u32 epoch=people_af_enabled_epoch();
    if (!epoch) return native;
    u32 focus=property(Z72_SUBJECT_AF_FOCUS),area=people_area(focus);
    if (!area) return native;
    u32 frame=WORD(job+0x180u),image=WORD(job+0xdcu);
    u32 kind=WORD(WORD(job+0x0cu)+4u);
    if (people_af_frame(job,kind,frame,WORD(FRAME_OWNER),image,area)!=ASSOC_NO_RESULT)
        return native;
    u32 orientation=WORD(job+0x1b8u);
    if (orientation>=8u || WORD(0xb186acc0u+4u*orientation)) return native;
    u32 faces=WORD(job+0x1c4u);
    if (faces>1) return native;
    int eye_stage=(BYTE(job+0x1cu)&FLAG_EYES)!=0;
    struct people_sample sample={.epoch=epoch,.focus=focus,.area=area,
                                 .tick=z72_subject_af_tick(),.is_face=faces,.known_x=-1,.known_y=-1};
    if (!z72_subject_af_roi_get(area,&sample.roi) ||
        (area==Z72_SUBJECT_AF_WIDE &&
         !z72_subject_af_contains(&sample.roi,HALF(job+0x19au),HALF(job+0x19cu)))) return native;
    if (faces) {
        if (!eye_stage) return native;
        const volatile u16 *entry=(const volatile u16 *)(job+0x1c8u);
        const volatile u16 *first=entry+EYE_WORD,*second=first+EYE_STRIDE;
        if ((entry[4]&255u) || (has_eye(first) && has_eye(second))) return native;
        sample.box=(struct face_hit){entry[0],entry[1],entry[2],entry[3],0};
        if (!box_valid(&sample.box) || !z72_subject_af_contains(&sample.roi,sample.box.x,sample.box.y)) return native;
        if (has_eye(first) || has_eye(second)) {
            const volatile u16 *known=has_eye(first) ? first : second;
            sample.known_x=known[0]; sample.known_y=known[1];
        }
    }
    apply(job,(const unsigned char *)image,&sample,eye_stage);
    capture((const unsigned char *)image,&sample);
    return native;
}

int people_af_ready(void)
{
    return WORD(SLOT_200)==NATIVE_STAGE && WORD(SLOT_203)==NATIVE_STAGE &&
        WORD(0x10271bd4u)==0x4ff0e92du && WORD(0x10271bd8u)==0x68404604u;
}

void people_af_install(void)
{
    if (!z72_subject_af_start_task(&task,2u,people_worker)) return;
    STORE(WORD(SLOT_200),(u32)people_stage);
    STORE(WORD(SLOT_203),(u32)people_stage);
}

static void collect(struct z72_diagnostic_log *log)
{
    refresh_stats(log);
    z72_diagnostics_u32(log,"enabled",!!people_af_enabled_epoch());
    z72_diagnostics_u32(log,"worker",LOAD(task.started));
    z72_diagnostics_u32(log,"head_runs",LOAD(head_runs));
    z72_diagnostics_u32(log,"peer_hits",LOAD(peer_hits));
    z72_diagnostics_u32(log,"head_frames",LOAD(head_boxes));
    z72_diagnostics_u32(log,"single_frames",LOAD(single_frames));
    z72_diagnostics_u32(log,"eye_frames",LOAD(eye_boxes));
}

const struct z72_diagnostics_source people_af_diagnostics={ "people_af", collect };
