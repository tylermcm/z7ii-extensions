/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_FOLLOW_H
#define Z72_SUBJECT_AF_FOLLOW_H

#include "subject_af_match.h"

/* Both structures are accessed under result_lock. Inference only submits a seed. */
static struct {
    struct subject_patch patch;
    struct z72_subject_af_hit hit;
    struct z72_subject_af_eye eye;
    u32 epoch,tick,source_tick;
    int valid;
} follow_seed;
static struct {
    struct subject_patch patch;
    unsigned char anchor[SUBJECT_TRACK_POINTS];
    struct z72_subject_af_hit hit;
    u32 epoch,source_tick,seed_tick,good_tick,attempt_tick;
    int valid,failed,vx,vy;
} follow_track;

static struct {
    struct z72_subject_af_hit hit;
    u32 epoch,tick;
} recent;

#ifdef Z72_BIRD_S4
/* Under result_lock. A body continuation cannot refresh its own anchor. */
static struct { u32 epoch,tick,x,y; } bird_head;

/* Keep the same subject through AF-ON, half-press and full press. Only a
 * live match may bridge a detection gap, never the overlay. */
enum { WIDE_SHUTTER_FULL=0xb18698e8u, WIDE_BURST_GRACE_MS=250u };
static struct {
    struct z72_subject_af_hit hit;
    u32 epoch,source,tick;
} burst_head;

static int wide_afc_held(u32 focus,int af_on)
{
    return focus==Z72_AF_FULL_TIME || (focus==Z72_AF_CONTINUOUS &&
        (WORD(WIDE_SHUTTER_FULL) || af_on || trap_button_focus_down() || NATIVE(0x1022cfa7u,u32,u32)(0x58u)));
}

/* Mild motion blur lowers contrast without necessarily moving the
 * structure. Only reconsider a near miss with residual texture and
 * positive zero-mean correlation >= 0.90 against the original head. */
static int wide_soft_match(const struct subject_patch *patch,const struct subject_patch_match *match)
{
    if (match->cost==2147483647 || match->error>12*SUBJECT_TRACK_POINTS) return 0;
    int a=0,b=0,aa=0,bb=0,ab=0;
    for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i) {
        int x=patch->pixels[i],y=match->pixels[i];
        a+=x; b+=y; aa+=x*x; bb+=y*y; ab+=x*y;
    }
    aa=aa*SUBJECT_TRACK_POINTS-a*a;
    bb=bb*SUBJECT_TRACK_POINTS-b*b;
    ab=ab*SUBJECT_TRACK_POINTS-a*b;
    if (bb<16*16*SUBJECT_TRACK_POINTS*SUBJECT_TRACK_POINTS ||
        bb>=aa || 4*bb<aa || ab<=0) return 0;
    return 100ull*(u32)ab*(u32)ab>=81ull*(u32)aa*(u32)bb;
}

/* The inference slot can be busy for several recognition jobs. On a
 * failed direct check, cache just the 24-pixel head plus the search
 * margin and 2x2 sample border. Never borrow the worker's buffer. */
static int wide_live_search(const unsigned char *image,struct subject_patch *patch,
                            int cached,int radius,u32 rows,struct subject_patch_match *match)
{
    if (cached) {
        const struct subject_plane plane={image,FACE_WIDTH,rows};
        return subject_patch_track_in(&plane,patch,0,0,0,radius,match) || wide_soft_match(patch,match);
    }
    enum { MAX_SIDE=2*SUBJECT_TRACK_LATE_RADIUS+28 };
    int side=2*radius+28;
    static _Alignas(64) u32 crop[MAX_SIDE*MAX_SIDE/4];
    static u32 busy;
    if (patch->side>24 || __atomic_exchange_n(&busy,1,__ATOMIC_ACQUIRE)) return 0;
    int left=subject_patch_limit(patch->x-side/2+2,0,FACE_WIDTH-side)&~3;
    int top=subject_patch_limit(patch->y-side/2,0,(int)rows-side);
    for (int y=0;y<side;++y) {
        const volatile u32 *row=(const volatile u32 *)(image+(top+y)*FACE_WIDTH+left);
        for (int i=0;i<side/4;++i) crop[y*(side/4)+i]=row[i];
    }
    const struct subject_plane view={(const unsigned char *)crop,side,side};
    patch->x-=left;
    patch->y-=top;
    int found=subject_patch_track_in(&view,patch,0,0,0,radius,match) || wide_soft_match(patch,match);
    STORE(busy,0);
    if (found) { match->x+=left; match->y+=top; }
    return found;
}

static int wide_burst_match(const unsigned char *pixels,int cached,u32 epoch,u32 tick,
                            const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit,
                            struct z72_subject_af_eye *eye,u32 *source_tick)
{
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return 0;
    burst_head.epoch=0;
    u32 source=follow_seed.source_tick;
    int automatic=(epoch&AREA_MASK)==Z72_SUBJECT_AF_AUTO;
    u32 limit=automatic ? FRESH_SOURCE_MS+CAPTURE_INTERVAL_MS : MAX_SOURCE_MS;
    int radius=automatic ? SUBJECT_TRACK_LATE_RADIUS : 6;
    if (!follow_seed.valid || follow_seed.epoch!=epoch || follow_seed.eye.target!=Z72_BIRD_HEAD ||
        tick-source>limit || !z72_subject_af_contains(roi,follow_seed.patch.x,follow_seed.patch.y)) {
        STORE(result_lock,0);
        return 0;
    }
    struct subject_patch patch=follow_seed.patch;
    struct z72_subject_af_hit head=follow_seed.hit;
    struct z72_subject_af_eye point=follow_seed.eye;
    STORE(result_lock,0);

    /* Keep the original reference and timestamp. A new inference wins. */
    u32 frame=WORD(RECOGNITION_FRAME);
    struct subject_patch_match match;
    if (!wide_live_search(pixels,&patch,cached,radius,z72_subject_af_luma_rows(epoch),&match) ||
        !z72_subject_af_contains(roi,match.x,match.y) ||
        frame!=WORD(RECOGNITION_FRAME) || z72_subject_af_tick()-source>limit) return 0;
    head.x=z72_subject_af_fraction(match.x,FACE_WIDTH);
    head.y=z72_subject_af_fraction(match.y,FACE_HEIGHT);
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return 0;
    int valid=follow_seed.valid && follow_seed.epoch==epoch && follow_seed.source_tick==source &&
        LOAD(generation)==epoch;
    if (valid && !automatic) burst_head=(__typeof__(burst_head)){head,epoch,source,tick};
    STORE(result_lock,0);
    if (!valid) return 0;
    *source_tick=source;
    *hit=head;
    *eye=point;
    if (tick-source>FRESH_SOURCE_MS+CAPTURE_INTERVAL_MS) eye->side=0;
    return 1;
}

/* Estimate a one-sample shift from the two 8x8 patches already in RAM.
 * Only the best offset gets another read from the uncached AF image. */
static int wide_head_shift(const struct subject_plane *plane,const struct subject_patch *patch,
                           unsigned char *probe,const struct z72_subject_af_roi *roi,
                           struct z72_subject_af_hit *hit)
{
    int best=2147483647,dx=0,dy=0;
    for (int y=-1;y<=1;++y) {
        for (int x=-1;x<=1;++x) {
            int cost=0;
            for (int j=1;j<=6;++j)
                for (int i=1;i<=6;++i)
                    cost+=subject_patch_abs(probe[(j+y)*8+i+x]-patch->pixels[j*8+i]);
            if (cost<best) { best=cost; dx=x; dy=y; }
        }
    }
    if (!dx && !dy) return 0;
    int step=(patch->side+4)/8;
    int x=patch->x+dx*step,y=patch->y+dy*step;
    if (!z72_subject_af_contains(roi,x,y) ||
        !subject_patch_sample_in(plane,x,y,patch->side,probe) ||
        subject_patch_error(probe,patch->pixels)>10*SUBJECT_TRACK_POINTS) return 0;
    hit->x=z72_subject_af_fraction(x,FACE_WIDTH);
    hit->y=z72_subject_af_fraction(y,FACE_HEIGHT);
    return 1;
}
#endif

static void subject_follow_hint(const struct z72_subject_af_detector *detector,u32 epoch,u32 tick)
{
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return;
    if (follow_track.valid && follow_track.epoch==epoch && tick-follow_track.good_tick<=SUBJECT_TRACK_GRACE)
        detector->hint(follow_track.patch.x,follow_track.patch.y);
    else if (!follow_seed.valid || follow_seed.epoch!=epoch) detector->hint(-1,0);
    STORE(result_lock,0);
}

static void subject_follow_offer(const struct z72_subject_af_detector *detector,u32 epoch,u32 source,
                                 u32 completed,const unsigned char *pixels,const struct z72_subject_af_hit *hit,
                                 int retry)
{
    if (completed-source>MAX_SOURCE_MS) return;
    struct subject_patch patch;
    patch.x=(u32)hit->x*FACE_WIDTH>>16;
    patch.y=(u32)hit->y*FACE_HEIGHT>>16;
    patch.side=subject_patch_limit((int)((u32)hit->width*FACE_WIDTH>>16),12,detector->max_patch);
    u32 rows=z72_subject_af_luma_rows(epoch);
    if ((unsigned)patch.y>=rows) return;
    const struct subject_plane plane={pixels,FACE_WIDTH,rows};
    int sampled=subject_patch_sample_in(&plane,patch.x,patch.y,patch.side,patch.pixels);
    int preview=detector->fresh_fallback!=0;
#ifdef Z72_BIRD_S4
    if (detector->eye) preview=1;
#endif
    if (!sampled && !preview) return;
    /* The stock AF callback may be confirming a track as the reply arrives.
     * The worker can yield briefly without holding up that callback. */
    for (unsigned waits=0;__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE);++waits) {
        if (!retry || waits==3u || z72_subject_af_tick()-completed>=4u) return;
        if (!z72_subject_af_current(epoch)) return;
        NATIVE(0x103dc539u,void,u32)(1u);
    }
    if (epoch==LOAD(generation)) {
#ifdef Z72_BIRD_S4
        if (detector->eye) {
            u32 target=detector->eye->point.target;
            if (target==Z72_BIRD_BODY_FOLLOW) {
                if (bird_head.epoch!=epoch || completed-bird_head.tick>350u ||
                    subject_patch_abs(patch.x-(int)bird_head.x)>(int)((u32)hit->width*FACE_WIDTH>>17) ||
                    subject_patch_abs(patch.y-(int)bird_head.y)>(int)((u32)hit->height*FACE_HEIGHT>>17)) {
                    STORE(result_lock,0);
                    return;
                }
            }
            if (target==Z72_BIRD_HEAD && sampled)
                bird_head=(__typeof__(bird_head)){epoch,source,patch.x,patch.y};
            follow_seed.valid=0;
        }
#endif
        if (preview) {
            recent.hit=*hit;
            recent.epoch=epoch;
            recent.tick=source;
        }
        if (sampled) {
            follow_seed.patch=patch;
            follow_seed.hit=*hit;
            follow_seed.source_tick=source;
            if (detector->eye) follow_seed.eye=detector->eye->point;
            follow_seed.epoch=epoch;
            follow_seed.tick=completed;
            follow_seed.valid=1;
        }
    }
    STORE(result_lock,0);
}

static void subject_follow_update(u32 epoch,u32 tick,const struct subject_plane *plane,const struct z72_subject_af_roi *roi)
{
    struct subject_patch_match match;
    if (follow_track.valid && (follow_track.epoch!=epoch || tick-follow_track.good_tick>SUBJECT_TRACK_GRACE ||
                             !z72_subject_af_contains(roi,follow_track.patch.x,follow_track.patch.y)))
        follow_track.valid=0;
    if (follow_track.valid && tick-follow_track.attempt_tick>=SUBJECT_TRACK_INTERVAL) {
        follow_track.attempt_tick=tick;
        int matched=subject_patch_track_in(plane,&follow_track.patch,follow_track.anchor,follow_track.vx,follow_track.vy,
                                    SUBJECT_TRACK_RADIUS,&match);
        if (matched && !z72_subject_af_contains(roi,match.x,match.y)) {
            follow_track.valid=0;
        } else if (matched) {
            follow_track.vx=subject_patch_limit(match.x-follow_track.patch.x,-6,6);
            follow_track.vy=subject_patch_limit(match.y-follow_track.patch.y,-6,6);
            subject_patch_update(&follow_track.patch,&match);
            follow_track.good_tick=tick;
            follow_track.failed=0;
        } else if (++follow_track.failed>=2) follow_track.valid=0;
    }
    if (follow_seed.valid && follow_seed.epoch==epoch) {
        u32 age=tick-follow_seed.tick;
        /* A GUI callback that began before the worker finished must not consume the seed. */
        if (age<0x80000000u) {
            follow_seed.valid=0;
            if (age<=SUBJECT_TRACK_GRACE &&
                subject_patch_track_in(plane,&follow_seed.patch,0,0,0,SUBJECT_TRACK_LATE_RADIUS,&match) &&
                z72_subject_af_contains(roi,match.x,match.y) &&
                (!follow_track.valid || (subject_patch_abs(match.x-follow_track.patch.x)<=12 &&
                                        subject_patch_abs(match.y-follow_track.patch.y)<=12))) {
                follow_track.patch=follow_seed.patch;
                follow_track.patch.x=match.x;
                follow_track.patch.y=match.y;
                for (unsigned i=0;i<SUBJECT_TRACK_POINTS;++i)
                    follow_track.patch.pixels[i]=follow_track.anchor[i]=match.pixels[i];
                follow_track.hit=follow_seed.hit;
                follow_track.source_tick=follow_seed.source_tick;
                follow_track.epoch=epoch;
                follow_track.seed_tick=follow_track.good_tick=follow_track.attempt_tick=tick;
                follow_track.valid=1;
                follow_track.failed=follow_track.vx=follow_track.vy=0;
            }
        }
    } else follow_seed.valid=0;
    if (follow_track.valid && tick-follow_track.seed_tick>SUBJECT_TRACK_EXPIRE)
        follow_track.valid=0;
}

static int subject_follow_read(const struct z72_subject_af_detector *detector,u32 epoch,u32 tick,const unsigned char *image,
                               const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit,
                               struct z72_subject_af_eye *eye,u32 *source_tick)
{
    const struct subject_plane plane={image,FACE_WIDTH,z72_subject_af_luma_rows(epoch)};
#ifdef Z72_BIRD_S4
    u32 focus=detector->peer_model==Z72_SUBJECT_AF_BIRD ? z72_af_focus(epoch_bank(epoch)) : 0;
    int burst=(epoch&AREA_MASK)==Z72_SUBJECT_AF_WIDE && focus &&
        wide_afc_held(focus,NATIVE(0x1022cfa7u,u32,u32)(0x5au)!=0);
#endif
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return 0;
    if (epoch!=LOAD(generation)) {
        STORE(result_lock,0);
        return 0;
    }
#ifdef Z72_BIRD_S4
    if (detector->peer_model==Z72_SUBJECT_AF_BIRD) {
        int verified=burst && burst_head.epoch==epoch && tick-burst_head.tick<=WIDE_BURST_GRACE_MS &&
            tick-burst_head.source<=MAX_SOURCE_MS && follow_seed.valid && follow_seed.epoch==epoch &&
            follow_seed.source_tick==burst_head.source &&
            z72_subject_af_contains(roi,(u32)burst_head.hit.x*FACE_WIDTH>>16,
                                    (u32)burst_head.hit.y*FACE_HEIGHT>>16);
        /* Preview reads a bounded snapshot, never the camera's gray plane.
         * Only a freshly matched frame can enter the AF candidate table. */
        if (!image) {
            if ((epoch&AREA_MASK)==Z72_SUBJECT_AF_AUTO &&
                (focus==Z72_AF_FULL_TIME || NATIVE(0x1022cfa7u,u32,u32)(0x5au) ||
                 NATIVE(0x1022cfa7u,u32,u32)(0x58u))) {
                int matched=auto_candidate.epoch==epoch && tick-auto_candidate.tick<=SUBJECT_TRACK_GRACE;
                if (matched) *hit=auto_candidate.hit;
                STORE(result_lock,0);
                return matched;
            }
            int valid=recent.epoch==epoch && tick-recent.tick<=FRESH_SOURCE_MS+CAPTURE_INTERVAL_MS &&
                z72_subject_af_contains(roi,(u32)recent.hit.x*FACE_WIDTH>>16,(u32)recent.hit.y*FACE_HEIGHT>>16);
            if (verified) *hit=burst_head.hit;
            else if (valid) *hit=recent.hit;
            STORE(result_lock,0);
            return verified || valid;
        }
        /* All focus modes need consecutive handoffs to establish a
         * wide-area head. Always recheck against the original source. */
        u32 age=tick-follow_seed.source_tick;
        int wide_head=(epoch&AREA_MASK)==Z72_SUBJECT_AF_WIDE && follow_seed.eye.target==Z72_BIRD_HEAD;
        u32 limit=FRESH_SOURCE_MS+(wide_head ? CAPTURE_INTERVAL_MS : 0u);
        int fresh=follow_seed.valid && follow_seed.epoch==epoch &&
            (age<=limit || verified) &&
            z72_subject_af_contains(roi,follow_seed.patch.x,follow_seed.patch.y);
        if (!fresh) {
            STORE(result_lock,0);
            return 0;
        }
        struct subject_patch patch=follow_seed.patch;
        *source_tick=follow_seed.source_tick;
        *hit=verified ? burst_head.hit : follow_seed.hit;
        if (eye) *eye=follow_seed.eye;
        if (verified) {
            patch.x=(u32)hit->x*FACE_WIDTH>>16;
            patch.y=(u32)hit->y*FACE_HEIGHT>>16;
            if (eye && age>limit) eye->side=0;
        }
        STORE(result_lock,0);
        unsigned char probe[SUBJECT_TRACK_POINTS];
        if (!subject_patch_sample_in(&plane,patch.x,patch.y,patch.side,probe)) return 0;
        if (subject_patch_error(probe,patch.pixels)<=10*SUBJECT_TRACK_POINTS) return 1;
        return wide_head && wide_head_shift(&plane,&patch,probe,roi,hit);
    }
#endif
    if (follow_track.valid && follow_track.epoch==epoch && tick-follow_track.good_tick>=0x80000000u)
        tick=follow_track.good_tick;
    if (image) subject_follow_update(epoch,tick,&plane,roi);
    int valid=follow_track.valid && follow_track.epoch==epoch &&
        tick-follow_track.good_tick<=SUBJECT_TRACK_GRACE && tick-follow_track.seed_tick<=SUBJECT_TRACK_EXPIRE &&
        z72_subject_af_contains(roi,follow_track.patch.x,follow_track.patch.y);
    if (valid) {
        if (source_tick) *source_tick=follow_track.source_tick;
        *hit=follow_track.hit;
        hit->x=z72_subject_af_fraction(follow_track.patch.x,FACE_WIDTH);
        hit->y=z72_subject_af_fraction(follow_track.patch.y,FACE_HEIGHT);
    } else if (detector->fresh_fallback && recent.epoch==epoch && tick-recent.tick<=detector->fresh_fallback &&
        z72_subject_af_contains(roi,(u32)recent.hit.x*FACE_WIDTH>>16,(u32)recent.hit.y*FACE_HEIGHT>>16)) {
        if (source_tick) *source_tick=recent.tick;
        *hit=recent.hit;
        valid=1;
    }
    STORE(result_lock,0);
    return valid;
}

#endif
