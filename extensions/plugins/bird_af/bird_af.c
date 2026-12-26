/* SPDX-License-Identifier: MIT */
#include "bird_af.h"

typedef z72_u32 u32;
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,b) __atomic_store_n(&(a),b,__ATOMIC_RELEASE)

#ifdef Z72_BIRD_S4
#include "bird_twostage_infer.h"
static struct z72_subject_af_eye_output bird_eye_output;
static struct z72_subject_af_peer_eye local_eye;
#include "timing.h"
#else
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
static struct z72_subject_af_task bird_assist_task;
#define BIRD_CASCADE_TRIAL
#include "bird_cascade_live.h"
#include "bird_fixed_parallel.h"
#include "bird_eye_infer.h"
#endif

static void bird_refine_eye(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                            struct z72_subject_af_hit *hit)
{
#ifdef Z72_BIRD_S4
    (void)frame; (void)roi; (void)hit;
    const struct z72_subject_af_work *work=z72_subject_af_bird_work();
    const struct z72_subject_af_peer_eye *eye=
        work->tag==Z72_BIRD_WORK_TAG ? z72_subject_af_bird_eye() : &local_eye;
    bird_eye_output.point=(struct z72_subject_af_eye){.target=work->target};
    int applied=work->target==Z72_BIRD_HEAD && eye->tag==Z72_BIRD_EYE_TAG;
    if (applied) {
        bird_eye_output.point.dx=eye->dx;
        bird_eye_output.point.dy=eye->dy;
        bird_eye_output.point.side=eye->side;
    }
    bird_record_eye(0,applied);
#else
    int x=(u32)hit->x*BIRD_FRAME_W>>16,y=(u32)hit->y*BIRD_FRAME_H>>16;
    int side=(u32)hit->width*BIRD_FRAME_W>>16;
    int eye[3];
    bird_eye_locate(frame,x,y,side,eye);
    int limit=side*BIRD_EYE_MAX_MOVE_PERCENT/100;
    int in_roi=z72_subject_af_contains(roi,eye[0],eye[1]);
    int within_move=eye[0]>=x-limit && eye[0]<=x+limit && eye[1]>=y-limit && eye[1]<=y+limit;
    if (!in_roi || !within_move || eye[2]<BIRD_EYE_GATE) return;
    hit->x=z72_subject_af_fraction(eye[0],BIRD_FRAME_W);
    hit->y=z72_subject_af_fraction(eye[1],BIRD_FRAME_H);
#endif
}

static int bird_detect(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                       u32 epoch,struct z72_subject_af_hit *hit)
{
#ifdef Z72_BIRD_S4
    return bird_twostage_detect(frame,roi,epoch,z72_subject_af_current,hit,&local_eye);
#else
    return bird_cascade_detect(frame,roi,epoch,z72_subject_af_current,hit);
#endif
}

const struct z72_subject_af_detector bird_detector={
    .detect=bird_detect,.max_patch=24,.peer_model=Z72_SUBJECT_AF_BIRD,
    .refine=bird_refine_eye,
#ifdef Z72_BIRD_S4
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
