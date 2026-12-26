/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_JOINT_LIVE_H
#define Z72_BIRD_JOINT_LIVE_H

#define Z72_AF_FULL_FRAME
#define Z72_BIRD_JOINT
#define BIRD_JOINT_WEIGHTS "bird_fine_weights.h"
#include "bird_fixed_infer.h"
#include "bird_joint_select.h"
#include "rank_infer.h"

static int bird_joint_box(const struct bird_joint_result *result,const struct z72_subject_af_roi *roi,
                          struct z72_subject_af_hit *hit)
{
    const struct bird_joint_body *body=&result->body;
    int complete=result->head.side && result->small.side && body->width;
    int choice=complete ? bird_rank_choose(result,roi) : -1;
    struct bird_direct_pick pick=choice<0 ? bird_joint_selected(*result) :
        choice==0 ? result->head : choice==1 ? result->small : (struct bird_direct_pick){0};
    int x=pick.x,y=pick.y,w=bird_fixed_clamp(pick.side,8,44),h=w;
    int target=Z72_BIRD_HEAD;
    if (choice<0 ? !bird_joint_head_match(result,BIRD_JOINT_SUPPORT,BIRD_JOINT_HEAD_GATE) : choice!=0) {
        if (pick.side) {
            /* Preserve the small-bird focus point. Its training targets
             * have a long side of at most 28 pixels. */
            target=Z72_BIRD_SMALL;
            if (body->score>=-512 && bird_joint_supported(body,&pick)) {
                w=bird_fixed_clamp(body->width,8,28);
                h=bird_fixed_clamp(body->height,8,28);
            }
        } else {
            /* An unconfirmed body may only continue an existing head track. */
            if (choice!=2 && (body->score < -512 || body->width<28 || body->height<28 ||
                body->width>3*body->height || body->height>3*body->width ||
                body->x<6 || body->x>=BIRD_FRAME_W-6 || body->y<6 || body->y>=BIRD_FRAME_H-6 ||
                !z72_subject_af_contains(roi,body->x,body->y))) return 0;
            target=choice==2 || (choice<0 && body->width>=112 && body->height>=112) ?
                Z72_BIRD_BODY : Z72_BIRD_BODY_FOLLOW;
            x=body->x; y=body->y;
            w=bird_fixed_clamp(body->width,1,BIRD_FRAME_W-1);
            h=bird_fixed_clamp(body->height,1,BIRD_FRAME_H-1);
        }
    }
    hit->x=z72_subject_af_fraction(x,BIRD_FRAME_W);
    hit->y=z72_subject_af_fraction(y,BIRD_FRAME_H);
    hit->width=z72_subject_af_fraction(w,BIRD_FRAME_W);
    hit->height=z72_subject_af_fraction(h,BIRD_FRAME_H);
    return target;
}

static __attribute__((unused)) int bird_joint_detect(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                             uint32_t epoch,int (*current)(uint32_t),struct z72_subject_af_hit *hit)
{
    struct bird_joint_result result=bird_joint_locate(frame,roi);
    if (current && !current(epoch)) return 0;
    return bird_joint_box(&result,roi,hit);
}

#endif
