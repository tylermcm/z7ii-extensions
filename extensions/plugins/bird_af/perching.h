/* SPDX-License-Identifier: MIT */
#include "perch_features.h"
#include "perch_cnn.h"
#include "perch_trees.h"

/* Companion worker only. This confirmation never feeds the flight seed. */
static struct {
    uint32_t head_tick;
    int valid,x,y,value,head;
} bp;
struct bp_candidate { int x,y,value,solid; };

static int bp_rank(const int *f)
{
    int sum=BP_BIAS;
    for(int i=0;i<112;i++){
        const struct bm_node *p=bp_trees[i];
        for(int k=0;k<4 && p->feature!=255;k++)
            p=bp_trees[i]+(f[p->feature]<=p->value?p->left:p->right);
        sum+=p->value;
    }
    return sum;
}
static int bp_update(const uint8_t *im,const int16_t *fine,const int16_t *body,const struct z72_subject_af_roi *roi,
                     int next,uint32_t tick,int active,int kind,struct z72_subject_af_hit *hit,int pending_switch)
{
    if(!next) {bp.valid=0;bp.head=0;}
    if(kind==Z72_BIRD_HEAD) {bp.head=1;bp.head_tick=tick;}
    if(bp.head && tick-bp.head_tick>350u)bp.head=0;
    if(active || pending_switch || (kind && (kind!=Z72_BIRD_BODY_FOLLOW || bp.head))) {
        bp.valid=0;
        return kind;
    }
    struct bp_raw peaks[BP_MAX];
    int count=bp_peaks(fine,roi,peaks),num=0;
    struct bp_candidate top[3];
    for(int i=0;i<count;i++) {
        int f[BP_N];
        bp_features(im,fine,body,peaks[i].x,peaks[i].y,f);
        int value=bp_rank(f);
        int j=num;
        while(j && top[j-1].value<value) {
            if(j<3)top[j]=top[j-1];
            j--;
        }
        if(j<3) {
            top[j]=(struct bp_candidate){peaks[i].x,peaks[i].y,value,f[14]>=5 || f[15]>=5};
            if(num<3)num++;
        }
    }
    if(!num){bp.valid=0;return kind;}
    int best=-100000,sel=0;
    for(int j=0;j<num;j++) {
        const uint8_t *crop=im+(top[j].y-12)*384+top[j].x-12;
        int value=top[j].value+(bp_cnn(crop,384)>>2);
        if(value>best) {best=value;sel=j;}
    }
    int x=top[sel].x,y=top[sel].y;
    int confirmed=bp.valid && best>=32 && best+bp.value>=448 &&
        bf_dist(x,y,bp.x,bp.y)<=5 && top[sel].solid;
    bp.valid=1;bp.value=best;bp.x=x;bp.y=y;
    if(!confirmed) return kind;
    if(kind==Z72_BIRD_BODY_FOLLOW && bf_dist(x,y,hit->x*384>>16,hit->y*256>>16)>24)return kind;
    hit->x=z72_subject_af_fraction(x,384);
    hit->y=z72_subject_af_fraction(y,256);
    hit->width=z72_subject_af_fraction(8,384);
    hit->height=z72_subject_af_fraction(8,256);
    return Z72_BIRD_SMALL;
}
