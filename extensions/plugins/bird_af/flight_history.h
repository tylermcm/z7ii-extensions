/* SPDX-License-Identifier: MIT */
#ifndef BIRD_FLIGHT_HISTORY_H
#define BIRD_FLIGHT_HISTORY_H
enum { BF_TOP=5,BF_N=21 };
struct bf_peak { int x,y,score; };
struct bf_history { struct bf_peak p[BF_TOP]; int count; };
static void bf_insert(struct bf_history *h,int x,int y,int score)
{
    int k=h->count;
    while(k && h->p[k-1].score<score) {
        if(k<BF_TOP)h->p[k]=h->p[k-1];
        k--;
    }
    if(k<BF_TOP) {
        h->p[k]=(struct bf_peak){x,y,score};
        if(h->count<BF_TOP)h->count++;
    }
}
static int bf_dist(int x,int y,int u,int v)
{
    int a=x-u,b=y-v;
    if(a<0)a=-a;
    if(b<0)b=-b;
    return a>b?a:b;
}
static void bf_features(const struct bf_history *last,const struct bf_history *older,
                        int x,int y,int s,int *p)
{
    int a=-2048,b=-2048,dist=64,prior=-2048,longer=-2048,triple=-2048;
    int err=64,length=64,combined=-2048,minimum=-2048,along=-2048,match=-2048;
    int max1=-2048,max2=-2048;
    for(int j=0;j<older->count;j++){
        const struct bf_peak *z=&older->p[j];
        int d=bf_dist(x,y,z->x,z->y);
        if(z->score-18*d>longer)longer=z->score-18*d;
        if(d<=32 && z->score>max2)max2=z->score;
    }
    for(int i=0;i<last->count;i++){
        const struct bf_peak *q=&last->p[i];
        int d=bf_dist(x,y,q->x,q->y);
        if(q->score-32*d>a) {a=q->score-32*d;dist=d;prior=q->score;}
        if(q->score-75*d>b)b=q->score-75*d;
        if(d<=16 && q->score>max1)max1=q->score;
        if(d>32)continue;
        for(int j=0;j<older->count;j++){
            const struct bf_peak *z=&older->p[j];
            int e=bf_dist(2*q->x-x,2*q->y-y,z->x,z->y);
            int value=q->score+z->score-48*e-16*d;
            if(value>triple){
                triple=value;err=e;length=d;along=z->score;match=q->score;
            }
            int weak=(q->score<z->score?q->score:z->score)-32*e-12*d;
            if(weak>minimum)minimum=weak;
            if(q->score+z->score-96*e>combined)combined=q->score+z->score-96*e;
        }
    }
    int vals[BF_N]={s,a,b,prior,dist,longer,triple,err,length,combined,minimum,along,match,
        max1,max2,s+a,s+b,2*s+triple,s+minimum,s+longer,s+max1+max2};
    for(int i=0;i<BF_N;i++)p[i]=vals[i];
}
#endif
