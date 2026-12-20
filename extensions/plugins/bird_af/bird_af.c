/* SPDX-License-Identifier: MIT */
#include "bird_af.h"

typedef z72_u32 u32;
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,b) __atomic_store_n(&(a),b,__ATOMIC_RELEASE)

#ifdef Z72_BIRD_S4
#include "bird_joint_live.h"
#define BIRD_EYE_WEIGHTS "bird_fine_eye_weights.h"
/* Leave core 0 free for GUISRV. The master uses the serial fallback. */
static int bird_fixed_parallel(const int16_t *src,int16_t *dst,unsigned width,unsigned height,
                               const struct bird_fixed_layer *layer,int relu)
{
    (void)src; (void)dst; (void)width; (void)height; (void)layer; (void)relu;
    return 0;
}
#else
static struct z72_subject_af_task bird_assist_task;
#define BIRD_CASCADE_TRIAL
#include "bird_cascade_live.h"
#include "bird_fixed_parallel.h"
#endif

#include "bird_eye_infer.h"

#ifdef Z72_BIRD_S4
static struct {
    int x,y,dx,dy,side;
    u32 tick;
} previous_eye;
static struct z72_subject_af_eye_output bird_eye_output;
static int previous_low;
/* One terminal result per eye inference, before the FD handoff. */
static struct {
    u32 roi,move,score,first,gap,parent,shift,weak,direct,confirmed;
} eye_gate;

static void bird_eye_reset(void) { previous_eye.side=0; }

static int bird_eye_consistent(int x,int y,int side,const int eye[3],int in_roi,int within_move,u32 tick)
{
    if (!in_roi || !within_move || eye[2]<-128) {
        if (!in_roi) ++eye_gate.roi;
        else if (!within_move) ++eye_gate.move;
        else ++eye_gate.score;
        bird_eye_reset();
        return 0;
    }
    int dx=eye[0]-x,dy=eye[1]-y;
    int radius=side/4;
    int low=eye[2]<-56;
    /* A low score on either frame requires both estimates near their respective
     * head centers and offsets stable to two pixels on the 384x256 plane. */
    int extra=low || previous_low;
    if (extra) radius=2;
    /* Compare offsets relative to the head, allowing the whole subject to move. */
    int accept=0;
    if (eye[2]>=BIRD_EYE_GATE) { ++eye_gate.direct; accept=1; }
    else if (!previous_eye.side) ++eye_gate.first;
    else if (tick-previous_eye.tick>250u) ++eye_gate.gap;
    else if (previous_eye.side*2<side || previous_eye.side>side*2 ||
             __builtin_abs(x-previous_eye.x)>side || __builtin_abs(y-previous_eye.y)>side)
        ++eye_gate.parent;
    else if (__builtin_abs(dx-previous_eye.dx)>radius || __builtin_abs(dy-previous_eye.dy)>radius)
        ++eye_gate.shift;
    else if (extra && (__builtin_abs(dx)>side/4 || __builtin_abs(dy)>side/4 ||
             __builtin_abs(previous_eye.dx)>previous_eye.side/4 ||
             __builtin_abs(previous_eye.dy)>previous_eye.side/4))
        ++eye_gate.weak;
    else { ++eye_gate.confirmed; accept=1; }
    previous_low=low;
    previous_eye=(__typeof__(previous_eye)){x,y,dx,dy,side,tick};
    return accept;
}

#include "timing.h"
#endif

static void bird_refine_eye(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                            struct z72_subject_af_hit *hit)
{
    int x=(u32)hit->x*BIRD_FRAME_W>>16,y=(u32)hit->y*BIRD_FRAME_H>>16;
    int side=(u32)hit->width*BIRD_FRAME_W>>16;
#ifdef Z72_BIRD_S4
    bird_eye_output.point.side=0;
    bird_eye_output.point.target=z72_subject_af_bird_work()->target;
    if (bird_eye_output.point.target!=Z72_BIRD_HEAD || side<=8) {
        bird_eye_reset();
        return;
    }
    u32 start=z72_subject_af_tick();
#endif
    int eye[3];
    bird_eye_locate(frame,x,y,side,eye);
    int limit=side*BIRD_EYE_MAX_MOVE_PERCENT/100;
    int in_roi=z72_subject_af_contains(roi,eye[0],eye[1]);
    int within_move=eye[0]>=x-limit && eye[0]<=x+limit && eye[1]>=y-limit && eye[1]<=y+limit;
#ifdef Z72_BIRD_S4
    int apply=bird_eye_consistent(x,y,side,eye,in_roi,within_move,start);
    bird_record_eye(z72_subject_af_tick()-start,apply);
    if (!apply) return;
    bird_eye_output.point.dx=eye[0]-x;
    bird_eye_output.point.dy=eye[1]-y;
    bird_eye_output.point.side=bird_fixed_clamp((side*22+50)/100,4,28);
#else
    if (!in_roi || !within_move || eye[2]<BIRD_EYE_GATE) return;
    hit->x=z72_subject_af_fraction(eye[0],BIRD_FRAME_W);
    hit->y=z72_subject_af_fraction(eye[1],BIRD_FRAME_H);
#endif
}

static int bird_detect(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                       u32 epoch,struct z72_subject_af_hit *hit)
{
#ifdef Z72_BIRD_S4
    return bird_joint_detect(frame,roi,epoch,z72_subject_af_current,hit);
#else
    return bird_cascade_detect(frame,roi,epoch,z72_subject_af_current,hit);
#endif
}

const struct z72_subject_af_detector bird_detector={
    .detect=bird_detect,.max_patch=24,.peer_model=Z72_SUBJECT_AF_BIRD,
    .refine=bird_refine_eye,
#ifdef Z72_BIRD_S4
    .reset=bird_eye_reset,
    .eye=&bird_eye_output,.preview_candidates=1,
    .timing=bird_record_detection,
#endif
};

int bird_af_prepare(void)
{
    if (!z72_subject_af_prepare()) return 0;
#ifndef Z72_BIRD_S4
    if (!LOAD(bird_assist_enabled)) {
        if ((int)bird_assist_event<=0) NATIVE(0x10361083u,void,u32 *)(&bird_assist_event);
        if ((int)bird_assist_event>0 && z72_subject_af_start_task(&bird_assist_task,1u,bird_assist_worker))
            STORE(bird_assist_enabled,1);
    }
#endif
    return 1;
}
