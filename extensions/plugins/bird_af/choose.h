/* SPDX-License-Identifier: MIT */
#ifndef BF_CHOOSE_H
#define BF_CHOOSE_H
struct bf_confirmation_trace {
    int reject,active,px,py,radius,branch,waiting,before_kind,peak,support,pending,miss;
};
static struct bf_confirmation_trace bf_confirm_trace;
struct bf_lock {
    int x,y,vx,vy,age,miss,px,py,pending,weak;
};
struct bf_choice { int x,y,kind,reason; };
struct bf_point { int x,y,score,support; };

static struct bf_choice bf_choose(struct bf_lock *tr,int kind,int x,int y,int quality,
    const struct bf_point *points,int n,int bound,int confirm,int low)
{
    struct bf_choice result={x,y,kind,0};
    int weak=kind==3 && quality<low;
    int reject=weak && (quality<BF_PATCH || tr->weak);
    tr->weak=weak;
    int active=tr->age>0;
    int px=tr->x+tr->vx*(1+tr->miss),py=tr->y+tr->vy*(1+tr->miss);
    int radius=bound+tr->miss*8;
    const struct bf_point *best=0,*follow=0;
    int peak=-99999,top=-99999;
    for(int i=0;i<n;i++){
        const struct bf_point *z=points+i;
        if(z->score>peak){peak=z->score;best=z;}
        if(!active)continue;
        int d=bf_dist(z->x,z->y,px,py);
        int value=z->score-8*d;
        if(d<=radius && value>top && z->score>=confirm) {top=value;follow=z;}
    }
    int raw=kind>0 && kind<4 && !reject;
    int remote=active && raw && bf_dist(x,y,px,py)>radius;
    int branch=reject?3:0;
    if(reject)result=(struct bf_choice){0,0,0,3};
    if(follow && (!raw || remote) && (kind!=1 || remote)) {
        branch=1;
        result=(struct bf_choice){follow->x,follow->y,3,1};
    } else if(best && (!raw || (kind!=1 && best->support && peak>=BF_SWITCH && bf_dist(x,y,best->x,best->y)>6)) &&
              peak>=(best->support?BF_FOLLOW:BF_FRESH)) {
        branch=2;
        result=(struct bf_choice){best->x,best->y,3,1};
    }
    bf_confirm_trace=(struct bf_confirmation_trace){reject,active,px,py,radius,branch,0,
        result.kind,peak,best?best->support:0,tr->pending,tr->miss};
    int present=result.kind>0 && result.kind<4;
    int jump=present && active && bf_dist(px,py,result.x,result.y)>radius;
    if(jump && !(tr->pending && bf_dist(result.x,result.y,tr->px,tr->py)<=bound)) {
        bf_confirm_trace.waiting=1;
        tr->pending=1; tr->px=result.x; tr->py=result.y;
        result=(struct bf_choice){0,0,0,2};
        present=0;
    } else tr->pending=0;
    if(present) {
        int dx=0,dy=0;
        if(active && !jump && !tr->miss) {
            dx=bird_fixed_clamp(result.x-tr->x,-16,16);
            dy=bird_fixed_clamp(result.y-tr->y,-16,16);
        }
        tr->vx=dx;tr->vy=dy;tr->miss=0;tr->age=1;
        tr->x=result.x;tr->y=result.y;
    } else if(active && ++tr->miss>=2) {
        tr->age=0;tr->pending=0;
    }
    return result;
}
#endif
