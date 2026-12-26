/* SPDX-License-Identifier: MIT */
#ifndef BIRD_MOTION_H
#define BIRD_MOTION_H
#include "motion_features.h"

struct bm_node { int value; uint8_t feature,left,right; };
#include "motion_weights.h"
#include "policy.h"
#include "flight_runtime.h"
#include "perching.h"

/* The companion's AF worker is the sole owner. Do not touch these buffers
 * until the cooperative convolution has completed on both cores. */
static struct {
    struct bm_frame frames[2];
    int slot,paired;
    struct bf_lock track;
    struct bf_history previous,older;
    struct bf_point points[BM_COUNT];
    uint32_t interval;
    struct z72_subject_af_roi roi;
    uint32_t epoch,tick,sequence;
    int rows[BM_COUNT*(BM_FEATURES+2)];
} bm;

static int bm_score(const int *f)
{
    int sum=BM_BIAS+BM_BASE;
    for (unsigned i=0;i<96;i++) {
        const struct bm_node *tree=bm_trees[i],*p=tree;
        for(int j=0;j<4 && p->feature!=255;j++)
            p=tree+(f[p->feature]<=p->value?p->left:p->right);
        sum+=p->value;
    }
    return sum;
}

static int bm_confirm_n,bm_confirm_next,bm_confirm_triple,bm_confirm_quality,bm_confirm_reason,bm_confirm_perch;

static int bm_update(const uint8_t *frame,const int16_t *fine,const int16_t *body,
                     const struct z72_subject_af_roi *roi,uint32_t epoch,uint32_t tick,uint32_t sequence,
                     int kind,struct z72_subject_af_hit *hit)
{
    int next=epoch && epoch==bm.epoch && sequence==bm.sequence+1u &&
        tick!=bm.tick && tick-bm.tick<=160u &&
        roi->left==bm.roi.left && roi->right==bm.roi.right &&
        roi->top==bm.roi.top && roi->bottom==bm.roi.bottom;
    uint32_t gap=tick-bm.tick;
    int triple=next && bm.paired && gap<=2*bm.interval && bm.interval<=2*gap;
    if(!next) {
        bm.previous.count=bm.older.count=0;
        volatile unsigned char *bytes=(volatile unsigned char *)&bm.track;
        for(unsigned i=0;i<sizeof(bm.track);i++)bytes[i]=0;
    } else if (!triple) {
        bm.older.count=0;
        bm.track.vx=bm.track.vy=0;
    }
    int n=0;
    if(next) {
        n=bm_features(triple ? &bm.frames[bm.slot] : 0,&bm.frames[bm.slot^1],frame,fine,body,
                      roi->left,roi->top,roi->right,roi->bottom,bm.rows);
        for(int i=0;i<n;i++) {
            int *r=bm.rows+i*(BM_FEATURES+2);
            int score=bm_score(r+2);
            bm.points[i]=bf_evaluate(r,&bm.previous,&bm.older,score);
            r[2]=score;
        }
    }
    bm.older=bm.previous;
    bm.previous.count=0;
    for(int i=0;i<n;i++) {
        const int *r=bm.rows+i*(BM_FEATURES+2);
        bf_insert(&bm.previous,r[0],r[1],r[2]);
    }
    int x=kind?(hit->x*384)>>16:0,y=kind?(hit->y*256)>>16:0;
    int quality=kind==Z72_BIRD_SMALL?bf_quality(frame,fine,body,x,y):9999;
    bm_confirm_n=n; bm_confirm_next=next; bm_confirm_triple=triple; bm_confirm_quality=quality;
    struct bf_choice pick=bf_choose(&bm.track,kind,x,y,quality,bm.points,n,BF_RADIUS,BF_HOLD,BF_WEAK);
    if(pick.reason==1) {
        hit->x=z72_subject_af_fraction(pick.x,384);
        hit->y=z72_subject_af_fraction(pick.y,256);
        hit->width=z72_subject_af_fraction(8,384);
        hit->height=z72_subject_af_fraction(8,256);
    }
    struct z72_subject_af_hit before=*hit;
    kind=bp_update(frame,fine,body,roi,next,tick,bm.track.age,pick.kind,hit,pick.reason==2);
    bm_confirm_reason=pick.reason;
    bm_confirm_perch=kind!=pick.kind || hit->x!=before.x || hit->y!=before.y;
    bm_store(&bm.frames[bm.slot],frame,fine);
    bm.slot^=1;
    bm.paired=next;bm.interval=gap;
    bm.epoch=epoch; bm.sequence=sequence; bm.tick=tick; bm.roi=*roi;
    return kind;
}
#endif
