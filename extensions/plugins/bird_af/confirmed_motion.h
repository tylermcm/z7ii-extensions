/* SPDX-License-Identifier: MIT */
#ifndef BIRD_CONFIRMED_MOTION_H
#define BIRD_CONFIRMED_MOTION_H
#include "motion.h"
#include "confirm_weights.h"

enum { BC_BRANCHES=3, BC_HISTORY=3, BC_FEATURES=91 };
struct bc_proposal {
    struct z72_subject_af_hit hit;
    int kind,x,y,quality,perch,reason;
    struct bf_confirmation_trace trace;
};
struct bc_entry { int kind,x,y,confidence; };
static struct {
    struct bf_lock alternate[2];
    __typeof__(bp) alternate_perch[2];
    struct bf_point points[BM_COUNT];
    int learned[BM_COUNT];
    struct bc_entry history[BC_HISTORY][BC_BRANCHES];
    uint32_t offered_sequence,offered_tick;
    int offered_x,offered_y,offered,stationary;
} bc;

static int bc_px(unsigned v,unsigned extent)
{
    return (int)((v*extent+32768u)>>16);
}

static int bc_visible(int kind) { return kind>0 && kind<4; }
static int bc_max(int a,int b) { return a>b?a:b; }
static int bc_min(int a,int b) { return a<b?a:b; }

static void bc_clear(volatile unsigned char *bytes,unsigned size)
{
    for(unsigned i=0;i<size;i++)bytes[i]=0;
}

static int bc_motion_score(const int *f)
{
    int sum=BC_MOTION_BIAS;
    for(unsigned i=0;i<40;i++) {
        const struct bm_node *tree=bc_motion_trees[i],*p=tree;
        for(int j=0;j<3 && p->feature!=255;j++)
            p=tree+(f[p->feature]<=p->value?p->left:p->right);
        sum+=p->value;
    }
    return sum;
}

static void bc_learned_scores(const struct bird_joint_result *r,const int16_t *fine)
{
    for(int i=0;i<bm_confirm_n;i++) {
        const struct bf_point *p=bm.points+i;
        const int *row=bm.rows+i*(BM_FEATURES+2);
        int f[60];
        f[0]=p->score;
        f[1]=p->support;
        for(int k=0;k<BM_FEATURES;k++) f[2+k]=row[2+k];
        f[56]=fine[(p->y/4*96+p->x/4)*8+4];
        f[57]=bf_dist(p->x,p->y,r->small.x,r->small.y);
        f[58]=bf_dist(p->x,p->y,r->head.x,r->head.y);
        f[59]=bf_dist(p->x,p->y,r->body.x,r->body.y);
        bc.learned[i]=bc_motion_score(f);
    }
}

static void bc_alternate(unsigned slot,const uint8_t *frame,const int16_t *fine,
                         const int16_t *body,const struct z72_subject_af_roi *roi,
                         uint32_t tick,int kind,int x,int y,int quality,struct bc_proposal *out)
{
    struct bf_lock *track=bc.alternate+slot;
    if(!bm_confirm_next) bc_clear((volatile unsigned char *)track,sizeof(*track));
    else if(!bm_confirm_triple) track->vx=track->vy=0;
    for(int i=0;i<bm_confirm_n;i++) {
        bc.points[i]=bm.points[i];
        int old=bm.points[i].score;
        if(slot || bm.points[i].support) {
            int mix=slot?256:64,offset=slot?(bm.points[i].support?192:96):128;
            bc.points[i].score=old+(((bc.learned[i]-old)*mix)>>8)+offset;
        }
    }
    struct bf_choice pick=bf_choose(track,kind,x,y,quality,bc.points,bm_confirm_n,BF_RADIUS,BF_HOLD,BF_WEAK);
    if(pick.reason==1) {
        out->hit.x=z72_subject_af_fraction(pick.x,384);
        out->hit.y=z72_subject_af_fraction(pick.y,256);
        out->hit.width=z72_subject_af_fraction(8,384);
        out->hit.height=z72_subject_af_fraction(8,256);
    }
    struct z72_subject_af_hit before=out->hit;
    bp=bc.alternate_perch[slot];
    out->kind=bp_update(frame,fine,body,roi,bm_confirm_next,tick,track->age,pick.kind,&out->hit,pick.reason==2);
    bc.alternate_perch[slot]=bp;
    out->perch=out->kind!=pick.kind || out->hit.x!=before.x || out->hit.y!=before.y;
    out->x=bc_px(out->hit.x,384);
    out->y=bc_px(out->hit.y,256);
    out->quality=quality;
    out->reason=pick.reason;
    out->trace=bf_confirm_trace;
}

static int bc_confidence(const int f[BC_FEATURES])
{
    int sum=BC_GUARD_BIAS;
    for(unsigned i=0;i<BC_GUARD_TREES;i++) {
        const struct bm_node *tree=bc_guard_trees[i],*p=tree;
        while(p->feature!=255) p=tree+(f[p->feature]<=p->value?p->left:p->right);
        sum+=p->value;
    }
    int lo=0,hi=1000;
    while(lo<hi) {
        int mid=(lo+hi)>>1;
        if(sum>=bc_confidence_cut[mid]) lo=mid+1;
        else hi=mid;
    }
    return lo;
}

static int bc_guard_features(unsigned i,const struct bc_proposal p[BC_BRANCHES],
                             const struct bird_joint_result *r,const uint8_t *frame,
                             const int16_t *fine,const int16_t *body,int rank,int rx,int ry)
{
    const struct bc_proposal *o=p+i;
    if(!bc_visible(o->kind)) return 0;
    const struct bf_confirmation_trace *t=&o->trace;
    int x=o->x,y=o->y;
    int f[BC_FEATURES];
    f[0]=rank; f[1]=o->kind; f[2]=t->reject; f[3]=t->active;
    f[4]=t->radius; f[5]=t->branch; f[6]=t->waiting; f[7]=o->quality;
    f[8]=t->before_kind; f[9]=o->reason; f[10]=o->perch; f[11]=t->peak;
    f[12]=t->support; f[13]=t->pending; f[14]=t->miss; f[15]=bm_confirm_n;
    int *e=f+16;
    bf_appearance(frame,fine,body,x,y,e);
    e[31]=bf_quality(frame,fine,body,x,y);
    e[32]=bf_dist(x,y,r->small.x,r->small.y);
    e[33]=bf_dist(x,y,r->head.x,r->head.y);
    e[34]=bf_dist(x,y,r->body.x,r->body.y);
    e[35]=bf_dist(x,y,rx,ry);
    e[36]=r->small.score; e[37]=r->head.score; e[38]=r->body.score;
    e[39]=r->body.width; e[40]=r->body.height;
    e[41]=bird_joint_supported(&r->body,&r->small);
    for(int k=0;k<4;k++) {
        int old=-4096,learned=-4096,count=0;
        int radius=2<<k;
        for(int j=0;j<bm_confirm_n;j++) {
            const struct bf_point *point=bm.points+j;
            if(bf_dist(x,y,point->x,point->y)>radius)continue;
            old=bc_max(old,point->score);
            learned=bc_max(learned,bc.learned[j]);
            count+=point->support;
        }
        e[42+2*k]=old; e[43+2*k]=learned; e[50+k]=count;
    }
    e[54]=bf_dist(x,y,t->px,t->py);
    e[55]=r->head.side; e[56]=r->small.side;
    e[57]=fine[(y/4*96+x/4)*8+4];
    f[74]=(int)i;
    for(unsigned j=0;j<BC_BRANCHES;j++) {
        f[78+j]=bc_visible(p[j].kind);
        f[75+j]=f[78+j]?bc_min(96,bf_dist(x,y,p[j].x,p[j].y)):96;
    }
    for(unsigned lag=0;lag<BC_HISTORY;lag++) {
        const struct bc_entry *h=bc.history[lag];
        int seen=bc_visible(h[i].kind),cross=96;
        for(unsigned j=0;j<BC_BRANCHES;j++) if(bc_visible(h[j].kind))
            cross=bc_min(cross,bf_dist(x,y,h[j].x,h[j].y));
        f[81+3*lag]=seen;
        f[82+3*lag]=seen?bc_min(96,bf_dist(x,y,h[i].x,h[i].y)):96;
        f[83+3*lag]=cross;
    }
    const struct bc_entry *last=&bc.history[0][i],*older=&bc.history[1][i];
    f[90]=bc_visible(last->kind)&&bc_visible(older->kind)?
        bc_min(96,bf_dist(x,y,2*last->x-older->x,2*last->y-older->y)):96;
    return bc_confidence(f);
}

static int bc_select(const struct bc_proposal p[BC_BRANCHES],const int score[BC_BRANCHES])
{
    int prior[BC_BRANCHES][2],peer[BC_BRANCHES];
    for(unsigned i=0;i<BC_BRANCHES;i++) {
        prior[i][0]=prior[i][1]=peer[i]=0;
        if(!bc_visible(p[i].kind))continue;
        const struct bc_entry *last=&bc.history[0][i],*older=&bc.history[1][i];
        if(bc_visible(last->kind) && bf_dist(p[i].x,p[i].y,last->x,last->y)<=14) {
            prior[i][0]=last->confidence;
            if(bc_visible(older->kind) && bf_dist(last->x,last->y,older->x,older->y)<=14 &&
               bf_dist(p[i].x,p[i].y,2*last->x-older->x,2*last->y-older->y)<=7)
                prior[i][1]=bc_min(last->confidence,older->confidence);
        }
        for(unsigned j=0;j<BC_BRANCHES;j++) if(i!=j && bc_visible(p[j].kind) &&
                bf_dist(p[i].x,p[i].y,p[j].x,p[j].y)<=4) peer[i]=1;
    }
    int active=bc_visible(p[0].kind) && (score[0]>=BC_BASE_FLOOR ||
        ((peer[0] || prior[0][1]>=BC_BASE_HISTORY) && score[0]>=BC_BASE_FLOOR-100));
    int best=-1,quality=-1;
    for(unsigned i=1;i<BC_BRANCHES;i++) {
        if(!bc_visible(p[i].kind) || score[i]<BC_NEW_FLOOR ||
           (bc_visible(p[0].kind) && p[i].x==p[0].x && p[i].y==p[0].y))continue;
        if(prior[i][1]<BC_NEW_HISTORY && !(peer[i] && prior[i][0]>=BC_NEW_HISTORY-110) &&
           score[i]<BC_NEW_FLOOR+155)continue;
        if(active && score[i]<score[0]+BC_NEW_MARGIN)continue;
        if(score[i]>quality) { best=(int)i; quality=score[i]; }
    }
    return best>=0?best:active?0:-1;
}

static void bc_update_history(const struct bc_proposal p[BC_BRANCHES],const int score[BC_BRANCHES])
{
    for(unsigned i=0;i<BC_BRANCHES;i++) {
        bc.history[2][i]=bc.history[1][i];
        bc.history[1][i]=bc.history[0][i];
        bc.history[0][i]=(struct bc_entry){p[i].kind,p[i].x,p[i].y,score[i]};
    }
}

static int bc_stationary_accept(const struct bc_proposal *p,int score,uint32_t tick,uint32_t sequence)
{
    unsigned gap=sequence-bc.offered_sequence;
    int same=bc.offered && gap && tick-bc.offered_tick<=160u && bf_dist(p->x,p->y,bc.offered_x,bc.offered_y)<=1;
    bc.stationary=same?bc_min(bc.stationary+1,BC_STATIONARY_FRAMES):0;
    bc.offered=1;
    bc.offered_tick=tick; bc.offered_sequence=sequence;
    bc.offered_x=p->x; bc.offered_y=p->y;
    if(bc.stationary<BC_STATIONARY_FRAMES || score>=BC_STATIONARY_FLOOR)return 1;
    for(int i=0;i<bm_confirm_n;i++) if(bf_dist(p->x,p->y,bm.points[i].x,bm.points[i].y)<=4 &&
            bc_max(bm.points[i].score,bc.learned[i])>=0)return 1;
    return 0;
}

static int bird_confirmed_motion(const struct bird_joint_result *r,const uint8_t *frame,
                                  const struct z72_subject_af_roi *roi,uint32_t epoch,uint32_t tick,
                                  uint32_t sequence,int rank,struct z72_subject_af_hit *hit)
{
    struct bc_proposal p[BC_BRANCHES];
    int rx=bc_px(hit->x,384),ry=bc_px(hit->y,256);
    int x=rank?(int)((hit->x*384u)>>16):0,y=rank?(int)((hit->y*256u)>>16):0;
    for(unsigned i=0;i<BC_BRANCHES;i++) p[i].hit=*hit;
    const int16_t *fine=bird_cascade_output,*body=bird_cascade_fine;
    p[0].kind=bm_update(frame,fine,body,roi,epoch,tick,sequence,rank,&p[0].hit);
    p[0].x=bc_px(p[0].hit.x,384); p[0].y=bc_px(p[0].hit.y,256);
    p[0].quality=bm_confirm_quality; p[0].perch=bm_confirm_perch;
    p[0].reason=bm_confirm_reason; p[0].trace=bf_confirm_trace;
    if(!bm_confirm_next) {
        bc_clear((volatile unsigned char *)bc.history,sizeof(bc.history));
        bc.offered=0;
    }
    bc_learned_scores(r,fine);
    __typeof__(bp) original_perch=bp;
    for(unsigned j=0;j<2;j++)bc_alternate(j,frame,fine,body,roi,tick,rank,x,y,p[0].quality,p+j+1);
    bp=original_perch;
    int score[BC_BRANCHES];
    for(unsigned i=0;i<BC_BRANCHES;i++)score[i]=bc_guard_features(i,p,r,frame,fine,body,rank,rx,ry);
    int selected=bc_select(p,score);
    bc_update_history(p,score);
    if(selected>=0) {
        if(!bc_stationary_accept(p+selected,score[selected],tick,sequence))return 0;
        *hit=p[selected].hit;
        return p[selected].kind;
    }
    return 0;
}
#endif
