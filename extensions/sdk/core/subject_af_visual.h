/* SPDX-License-Identifier: MIT */
/* Requests cross from AF to the recognition task. No image pointer leaves
 * the owner of the validated gray frame. Skip rather than wait on contention. */
struct meter_line { u32 sum,hits,ends,middle,variation,sides,texture; };
#include "subject_af_occlusion.h"

struct meter_key {
    u32 epoch,mode,center,size,aim,tick,lens,frame,session;
};
struct meter_feedback {
    struct meter_key key;
    u32 contrast,line,fading,paired,recognition_frame;
};
static struct meter_key meter_request;
static struct meter_feedback meter_view;
static u32 meter_view_lock;

static int meter_same(const struct meter_key *a,const struct meter_key *b)
{
    return a->session==b->session && a->epoch==b->epoch && a->mode==b->mode &&
        meter_delta(a->center&65535u,b->center&65535u)*4u<(a->size&65535u) &&
        meter_delta(a->center>>16,b->center>>16)*4u<(a->size>>16) &&
        meter_delta(a->size&65535u,b->size&65535u)*4u<(a->size&65535u) &&
        meter_delta(a->size>>16,b->size>>16)*4u<(a->size>>16) &&
        meter_delta(a->aim&65535u,b->aim&65535u)<=43u &&
        meter_delta(a->aim>>16,b->aim>>16)<=43u;
}

static inline int meter_occluded_refined(
    int best_line_idx,
    int best_slot,
    const u32 line_sums[40],
    const signed char line_pol[40],
    struct meter_line best_line,
    u32 ends_lo,
    u32 ends_hi)
{
    /* 1. Dual-end penetration gate: occluder must cross both sides of 31x31 patch. */
    if (ends_lo < 22u || ends_hi < 22u) {
        return 0;
    }

    /* 2. Same-polarity adjacent parallel-line consensus (50% threshold for thin branches). */
    int base = best_line_idx - best_slot;
    signed char pol = line_pol[best_line_idx];
    int hits = 1;
    u32 thr = best_line.sum >> 1;

    if (best_slot > 0 && line_pol[base + best_slot - 1] == pol && line_sums[base + best_slot - 1] >= thr) {
        hits++;
    }
    if (best_slot < 4 && line_pol[base + best_slot + 1] == pol && line_sums[base + best_slot + 1] >= thr) {
        hits++;
    }
    if (hits < 2) {
        return 0;
    }

    /* 3. Final check by the offline-fitted decision tree. */
    return meter_occluded(best_line);
}

/* Eight directions through a five-pixel strip. Sample the center of a
 * possible ridge and both flanks. Training uses the same order for ties. */
static int meter_line_test(const unsigned char *p)
{
    /* Only the sum ranks the 40 lines. Compute the remaining descriptors
     * once, on the winner. Light precedes dark for equal sums. */
    struct meter_line best={0};
    u32 line_sums[40];
    signed char line_pol[40];
    const unsigned char *winner=p;
    int advance=0,flank=0,polarity=1,idx=0,best_idx=0,best_slot=0;
    for (int swap=0;swap<2;++swap) {
        int across=swap ? 1 : FACE_WIDTH,along=swap ? FACE_WIDTH : 1;
        for (int slope=-2+swap;slope<=2-swap;++slope) {
            int step=2*along+slope*across;
            for (int offset=-2;offset<=2;++offset) {
                const unsigned char *center=p+offset*across;
                u32 light=0,dark=0;
                for (int i=-4;i<=4;++i) {
                    const unsigned char *q=center+i*step;
                    int m=*q,a=q[-3*across],b=q[3*across];
                    int hi=a>b ? a : b,lo=a<b ? a : b;
                    if (m>hi) light+=m-hi>80 ? 80 : m-hi;
                    else if (m<lo) dark+=lo-m>80 ? 80 : lo-m;
                }
                u32 sum=light>=dark ? light : dark;
                signed char pol=light>=dark ? 1 : -1;
                line_sums[idx]=sum;
                line_pol[idx]=pol;
                if (sum>best.sum) {
                    best.sum=sum;
                    best_idx=idx;
                    best_slot=offset+2;
                    winner=center;
                    advance=step;
                    flank=3*across;
                    polarity=pol;
                }
                ++idx;
            }
        }
    }
    int last=0,left=0,right=0;
    u32 ends_lo=0,ends_hi=0;
    for (int i=-4;i<=4;++i) {
        const unsigned char *q=winner+i*advance;
        int m=*q,a=q[-flank],b=q[flank];
        best.sides+=__builtin_abs(a-b);
        if (i!=-4) {
            best.variation+=__builtin_abs(m-last);
            best.texture+=__builtin_abs(a-left)+__builtin_abs(b-right);
        }
        last=m; left=a; right=b;
        int z=polarity>0 ? m-(a>b ? a : b) : (a<b ? a : b)-m;
        if (z<=0) continue;
        if (z>80) z=80;
        best.hits+=z>=14;
        if (i<=-3) { best.ends+=z; ends_lo+=(u32)z; }
        else if (i>=3) { best.ends+=z; ends_hi+=(u32)z; }
        if (i>=-1 && i<=1) best.middle+=z;
    }
    return meter_occluded_refined(best_idx,best_slot,line_sums,line_pol,best,ends_lo,ends_hi);
}

/* Sharpness proxy outside the central strip. A decrease after a lens
 * movement is only corroboration, never a focus command. */
static u32 meter_detail(const unsigned char *p)
{
    u32 detail=0;
    for (int y=-7;y<=7;y+=2) {
        for (int x=-7;x<=7;x+=2) {
            if (__builtin_abs(x)<5 && __builtin_abs(y)<5) continue;
            const unsigned char *q=p+y*FACE_WIDTH+x;
            detail+=__builtin_abs(4*q[0]-q[-1]-q[1]-q[-FACE_WIDTH]-q[FACE_WIDTH]);
        }
    }
    return detail;
}

/* Only a unique, freshly matched FD can seed this short bridge. A patch
 * match never refreshes the anchor, creates an FD or supplies a distance. */
static struct {
    struct meter_key key;
    unsigned char pixels[SUBJECT_TRACK_POINTS];
} meter_anchor;
static u32 meter_retry;

struct meter_image_cost { u32 measured,detail,model,rebound,patch,paired,flat,compared; };

static int meter_patch_matches(const struct meter_key *k,const unsigned char *pixels)
{
    unsigned char anchor[SUBJECT_TRACK_POINTS];
    if (__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) return 0;
    int current=k->tick-meter_anchor.key.tick<=CAPTURE_INTERVAL_MS &&
        meter_same(k,&meter_anchor.key);
    if (current)
        for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i) anchor[i]=meter_anchor.pixels[i];
    STORE(meter_view_lock,0);
    return current && subject_patch_error(pixels,anchor)<=8*SUBJECT_TRACK_POINTS;
}

/* The native AF worker can keep selecting a subject between FD reports.
 * Require two independent AF requests AND two fresh gray images. Save
 * only live texture, never an inference, focus command or estimated depth. */
static struct {
    struct meter_key key;
    u32 source;
    unsigned char pixels[SUBJECT_TRACK_POINTS];
} meter_probe;

static int meter_pair_matches(const struct meter_key *k,u32 source,const unsigned char *pixels,
                              struct meter_image_cost *cost)
{
    unsigned char prior[SUBJECT_TRACK_POINTS];
    if (__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) return 0;
    u32 frames=k->frame-meter_probe.key.frame;
    int distinct=frames && source!=meter_probe.source;
    int compare=distinct && frames<=3u && k->tick-meter_probe.key.tick<=CAPTURE_INTERVAL_MS &&
        meter_same(k,&meter_probe.key);
    if (compare)
        for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i) prior[i]=meter_probe.pixels[i];
    if (distinct || !meter_probe.key.mode) {
        meter_probe.key=*k;
        meter_probe.source=source;
        for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i) meter_probe.pixels[i]=pixels[i];
    }
    STORE(meter_view_lock,0);
    cost->compared=compare;
    return compare && subject_patch_error(pixels,prior)<=8*SUBJECT_TRACK_POINTS;
}

static enum meter_outcome meter_inspect(u32 job,struct meter_key k,const struct meter_feedback *prev,
                                         struct meter_image_cost *cost)
{
    u32 height=z72_af_luma_height(job,(k.mode>>3)&1u);
    u32 frame=WORD(job+0x180u),sequence=WORD(job);
    u32 image=subject_gray(job,k.mode&AREA_MASK,height);
    if (!image) return METER_IMAGE;
    u32 tick=z72_subject_af_tick();
    if (k.epoch!=LOAD(generation) || tick-k.tick>CAPTURE_INTERVAL_MS) return METER_STALE;
    int continuous=(k.mode>>12)==2u;
    u32 lens=WORD(LENS_POSITION);
    if (!continuous && k.lens!=lens) return METER_LENS;

    /* Resolve a unique current parent. AF-C can tolerate quantized size
     * changes only when the center is within two gray pixels. */
    u32 count=WORD(job+0x1c4u),matches=0,center=0;
    if (count>4u) return METER_AMBIGUOUS;
    for (u32 i=0;i<count;++i) {
        u32 fd=job+0x1c8u+56u*i;
        struct meter_key candidate=k;
        candidate.center=meter_fx(fd);
        candidate.size=meter_fx(fd+4u);
        u32 dx=meter_delta(k.center&65535u,candidate.center&65535u);
        u32 dy=meter_delta(k.center>>16,candidate.center>>16);
        if (meter_same(&k,&candidate) || (continuous && dx<=43u && dy<=43u &&
            3u*meter_delta(k.size&65535u,candidate.size&65535u)<(k.size&65535u) &&
            3u*meter_delta(k.size>>16,candidate.size>>16)<(k.size>>16))) {
            center=candidate.center;
            ++matches;
        }
    }
    if (matches>1u) return METER_AMBIGUOUS;
    if (count && !matches) return METER_MISMATCH;
    if (!count && !continuous) return METER_EMPTY;
    if (continuous && matches) {
        /* Translate the selected point with its parent, never change eyes.
         * The consumer must separately match this position before use. */
        int x=(int)(k.aim&65535u)+(int)(center&65535u)-(int)(k.center&65535u);
        int y=(int)(k.aim>>16)+(int)(center>>16)-(int)(k.center>>16);
        if ((u32)x>=FULL_WIDTH || (u32)y>=FULL_HEIGHT) return METER_BORDER;
        k.aim=(u32)x|((u32)y<<16);
        k.center=center;
    }
    u32 x=z72_subject_af_div(2u*(k.aim&65535u)+21u,43u);
    u32 y=z72_subject_af_div(2u*(k.aim>>16)+21u,43u);
    if (x<15u || y<15u || x>=FACE_WIDTH-15u || y>=height-15u) return METER_BORDER;
    k.tick=tick;
    unsigned char patch[SUBJECT_TRACK_POINTS];
    int sampled=continuous && subject_patch_sample((const unsigned char *)image,x,y,16,patch);
    if (!matches) {
        if (!sampled) { cost->flat=1; return METER_EMPTY; }
        if (meter_patch_matches(&k,patch)) cost->patch=1;
        else {
            if (WORD(RECOGNITION_FRAME)!=frame || WORD(LENS_POSITION)!=lens ||
                !meter_pair_matches(&k,sequence,patch,cost)) return METER_EMPTY;
            cost->paired=1;
        }
    }

    /* Lens movement between the AF request and acquisition is normal in
     * AF-C. Bind the observation to the current reading instead. */
    cost->rebound=k.lens!=lens;
    k.lens=lens;
    const unsigned char *p=(const unsigned char *)image+y*FACE_WIDTH+x;
    u32 start=meter_us();
    u32 detail=meter_detail(p);
    u32 middle=meter_us();
    u32 line=meter_line_test(p);
    u32 stop=meter_us();
    cost->measured=1;
    cost->detail=middle-start;
    cost->model=stop-middle;
    /* The frame descriptor is recycled. Nikon copies its sequence to job[0]. */
    struct meter_feedback v={k,detail,line,0,cost->paired,sequence};
    if (!v.paired && !prev->paired && prev->key.lens!=k.lens && tick-prev->key.tick<=FRESH_SOURCE_MS &&
        meter_same(&k,&prev->key) && prev->contrast>=480u && v.contrast*3u<prev->contrast*2u)
        v.fading=1;
    if (WORD(LENS_POSITION)!=k.lens || WORD(RECOGNITION_FRAME)!=frame ||
        WORD(frame+8u)!=sequence || k.epoch!=LOAD(generation)) return METER_CHANGED;
    if (__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) return METER_BUSY;
    if (matches) meter_probe.key.mode=0;
    if (matches && sampled) {
        meter_anchor.key=k;
        for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i) meter_anchor.pixels[i]=patch[i];
    }
    meter_view=v;
    STORE(meter_view_lock,0);
    return METER_PUBLISHED;
}

static void meter_capture(u32 job)
{
    if (__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) return;
    struct meter_key k=meter_request;
    struct meter_feedback prev=meter_view;
    u32 retry=meter_retry;
    meter_request.mode=0;
    STORE(meter_view_lock,0);
    u32 focus=k.mode>>12;
    if ((focus!=1u && focus!=2u) || ((k.mode>>3)&1u)!=z72_af_bank() ||
        k.session!=LOAD(meter_session)) return;
    struct meter_times *t=&meter_times[focus-1u];
    struct meter_image_cost cost={0};
    u32 start=meter_us();
    enum meter_outcome outcome=meter_inspect(job,k,&prev,&cost);
    u32 stop=meter_us();
    if ((outcome==METER_AMBIGUOUS || outcome==METER_MISMATCH) &&
        !__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) {
        meter_anchor.key.mode=0;
        meter_probe.key.mode=0;
        meter_view.key.mode=0;
        STORE(meter_view_lock,0);
    }
    /* A non-image job can arrive before the next usable gray frame. Give
     * AF-C one more opportunity within the original age and epoch limits.
     * Never overwrite a newer request or retry an ambiguous match. */
    if (focus==2u && !retry && (outcome==METER_IMAGE || outcome==METER_EMPTY) &&
        !__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) {
        if (!meter_request.mode) {
            meter_request=k;
            meter_retry=1;
        }
        STORE(meter_view_lock,0);
    }
    STORE(t->outcome[outcome],LOAD(t->outcome[outcome])+1u);
    if (retry) STORE(t->retry,LOAD(t->retry)+1u);
    if (cost.rebound) STORE(t->rebound,LOAD(t->rebound)+1u);
    if (cost.patch) STORE(t->patch,LOAD(t->patch)+1u);
    if (cost.paired) STORE(t->paired,LOAD(t->paired)+1u);
    if (cost.compared) STORE(t->compared,LOAD(t->compared)+1u);
    if (cost.flat) STORE(t->flat,LOAD(t->flat)+1u);
    /* Include rejected requests in the per-request average. Count only
     * actual inference calls in the model and detail averages. */
    if (!(LOAD(t->visual.runs)&63u)) {
        u32 a=meter_us();
        meter_record(&meter_clock_cost,meter_us()-a);
    }
    meter_record(&t->visual,stop-start);
    if (cost.measured) {
        meter_record(&t->model,cost.model);
        meter_record(&t->detail,cost.detail);
    }
}

/* The AF worker may consume or request the same recognition frame more
 * than once. Keep the recognition counter separate from the AF request key. */
static struct {
    struct meter_key key;
    u32 recognition_frame,count;
} meter_occlusion;

static u32 meter_count_occlusion(const struct meter_feedback *v)
{
    if (!v->line || !meter_same(&v->key,&meter_occlusion.key) ||
        v->key.tick-meter_occlusion.key.tick>CAPTURE_INTERVAL_MS)
        meter_occlusion.count=0;

    if (meter_occlusion.key.mode && v->key.session==meter_occlusion.key.session &&
        v->key.epoch==meter_occlusion.key.epoch) {
        u32 advance=v->recognition_frame-meter_occlusion.recognition_frame;
        if (!advance || advance>=0x80000000u) return meter_occlusion.count;
    }

    meter_occlusion.key=v->key;
    meter_occlusion.recognition_frame=v->recognition_frame;
    if (v->line && meter_occlusion.count<2u) ++meter_occlusion.count;
    return meter_occlusion.count;
}

static int meter_visual(const struct meter_key *k,u32 *occluded_frames)
{
    if (__atomic_exchange_n(&meter_view_lock,1,__ATOMIC_ACQUIRE)) return 0;
    meter_request=*k;
    meter_retry=0;
    struct meter_feedback v=meter_view;
    STORE(meter_view_lock,0);
    if (k->tick-v.key.tick>CAPTURE_INTERVAL_MS || k->lens!=v.key.lens ||
        !meter_same(k,&v.key) || (v.paired && (k->frame==v.key.frame || k->frame-v.key.frame>3u))) {
        meter_occlusion.count=0;
        return 0;
    }
    *occluded_frames=meter_count_occlusion(&v);
    struct meter_times *t=&meter_times[(k->mode>>12)-1u];
    STORE(t->matched,LOAD(t->matched)+1u);
    return v.line ? (v.fading ? 2 : 1) : 0;
}
