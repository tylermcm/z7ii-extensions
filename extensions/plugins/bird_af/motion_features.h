/* SPDX-License-Identifier: MIT */
#ifndef BIRD_MOTION_FEATURES_H
#define BIRD_MOTION_FEATURES_H
#include <stdint.h>
enum { BM_COLS=96,BM_ROWS=64,BM_COUNT=192,BM_FEATURES=54 };
struct bm_frame { uint8_t pixels[384*256]; int16_t heat[BM_COLS*BM_ROWS]; };
static void bm_store(struct bm_frame *state,const uint8_t *im,const int16_t *f) {
    for (int i=0;i<384*256;i++) state->pixels[i]=im[i];
    for (int i=0;i<96*64;i++) state->heat[i]=f[8*i+4];
}
static int bm_abs(int n) { return n<0 ? -n:n; }
static int bm_min(int a,int b) { return a<b?a:b; }
static int bm_max(int a,int b) { return a>b?a:b; }
/* Estimate background translation on sparse samples, then refine within one pixel. */
static int bm_cost(const uint8_t *a,const uint8_t *b,int dx,int dy) {
    int sum=0;
    for (int y=40;y<224;y+=16) for(int x=56;x<336;x+=16) {
        int i=384*y+x;
        sum+=bm_min(bm_abs(a[i]-b[i+dx+384*dy]),48);
    }
    return sum;
}
static int bm_shift(const uint8_t *a,const uint8_t *b,int *dx,int *dy) {
    int best=bm_cost(a,b,0,0);
    *dx=0;*dy=0;
    if (!best) return 0;
    for(int step=3;step>=1;step-=2) {
        int r=step==3?9:2, x0=*dx,y0=*dy;
        for(int y=y0-r;y<=y0+r;y+=step) for(int x=x0-r;x<=x0+r;x+=step) {
            int score=bm_cost(a,b,x,y);
            if(score<best) { best=score; *dx=x; *dy=y; }
        }
    }
    return best;
}
static int bm_features(const struct bm_frame *older,const struct bm_frame *prev,const uint8_t *im,const int16_t *f,const int16_t *body,
                       int left,int top,int right,int bottom,int *rows) {
    int dx,dy;
    int cost=bm_shift(im,prev->pixels,&dx,&dy);
    int count=0,ox=0,oy=0;
    if(older) bm_shift(prev->pixels,older->pixels,&ox,&oy);
    for (int by=0;by<64;by+=8) for(int bx=0;bx<96;bx+=8) {
        int peak=-1900,first=-1,moving=-1,motion=-32768;
        for(int y=by;y<by+8;y++) for(int x=bx;x<bx+8;x++) {
            int j=y*96+x;
            int z=f[8*j+4],px=4*x+2,py=4*y+2;
            if(px<left || px>=right || py<top || py>=bottom)continue;
            if(z>peak) { peak=z; first=j; }
            if(px<16 || px>=368 || py<16 || py>=240)continue;
            int a=py*384+px,b=a+dy*384+dx;
            int diff=im[a-385]+im[a-383]+im[a+383]+im[a+385]
                    -prev->pixels[b-385]-prev->pixels[b-383]-prev->pixels[b+383]-prev->pixels[b+385];
            int rank=bm_abs(diff)*6+bm_max(z,-3200);
            if(bm_abs(diff)>=64 && rank>motion) { motion=rank; moving=j; }
        }
        for(int branch=0;branch<2;branch++) {
        int idx=branch?moving:first;
        if(branch && moving==first)continue;
        if(idx<0) continue;
        const int16_t *p=f+8*idx;
        int best=p[4];
        int cx=idx%96,cy=idx/96;
        int x=4*cx+bird_direct_offset(p[5]),y=4*cy+bird_direct_offset(p[6]);
        if(branch) { x=4*cx+2; y=4*cy+2; }
        int u=x+dx,v=y+dy;
        if(x<12 || y<12 || x>=372 || y>=244 || u<16 || v<16 || u>=368 || v>=240 ||
           x<left || x>=right || y<top || y>=bottom) continue;
        int low=255,high=0,delta=0,center=0,ring=0,ringerr=0,past=0;
        int topdiff=0,texture=0;
        for(int j=-8;j<=8;j+=2) for(int i=-8;i<=8;i+=2) {
            int here=(y+j)*384+x+i;
            int a=im[here],b=prev->pixels[(v+j)*384+u+i];
            if(bm_abs(i)<=2 && bm_abs(j)<=2) {
                center+=a;past+=b;
                delta+=bm_abs(a-b);
                topdiff=bm_max(topdiff,bm_abs(a-b));
                low=bm_min(low,a);high=bm_max(high,a);
            } else {
                ring+=a;ringerr+=bm_abs(a-b);
                texture+=bm_abs(a-im[here+1])+bm_abs(a-im[here+384]);
            }
        }
        /* No extrapolation from a static crop or a global brightness change. */
        if(topdiff<8 || delta*12<=ringerr) continue;
        int *r=rows+count*(BM_FEATURES+2);
        *r++=x;*r++=y;
        *r++=best; *r++=p[0]; *r++=p[7];
        int bh=-8192,sh=-8192,other=-8192,adj=0;
        for(int j=-2;j<=2;j++) for(int i=-2;i<=2;i++) {
            int q=(cy+j)*96+cx+i;
            bh=bm_max(bh,body[((cy+j)/2*48+(cx+i)/2)*5]);
            sh=bm_max(sh,f[8*q]);
            if(i||j) other=bm_max(other,f[8*q+4]);
            adj+=f[8*q+4];
        }
        *r++=bh;*r++=sh;*r++=best-other;*r++=adj;
        *r++=8*center-ring;*r++=high-low;*r++=center-past;*r++=delta;*r++=ringerr;
        *r++=topdiff;*r++=texture;*r++=delta*8-ringerr;*r++=cost;
        int prevscore=-8192,gap=0,prior=-8192,closest=-8192,residual=9999,match=-8192;
        for(int j=-3;j<=3;j++) for(int i=-3;i<=3;i++) {
            int z=prev->heat[(v/4+j)*96+u/4+i];
            int dist=i*i+j*j;
            if(!dist) prior=z;
            closest=bm_max(closest,z-dist*60);
            if(z>prevscore) { prevscore=z;gap=dist; }
            if(z<-2200) continue;
            int error=0;
            for(int t=-2;t<=2;t+=2) for(int k=-2;k<=2;k+=2)
                error+=bm_abs(im[(y+t)*384+x+k]-prev->pixels[(v+4*j+t)*384+u+4*i+k]);
            if(error<residual) { residual=error;match=z; }
        }
        *r++=prevscore;*r++=gap;*r++=prior;*r++=closest;*r++=residual;*r++=match;
        *r++=best-prevscore;*r++=prevscore-prior;*r++=delta-residual;*r++=best+closest;
        for(int rad=1;rad<=7;rad+=3) {
            int a=0,b=0,c=0,d=0;
            for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) {
                int val=im[(y+j*rad)*384+x+i*rad],old=prev->pixels[(v+j*rad)*384+u+i*rad];
                a+=val;b+=bm_abs(val-old);c+=val*i;d+=val*j;
            }
            *r++=a*8-ring;*r++=b;*r++=bm_abs(c);*r++=bm_abs(d);
        }
        *r++=bm_abs(8*center-ring);
        *r++=branch;
        *r++=peak-best;
        /* Check the older observation at both the stationary background
         * and constant-velocity positions, compensating each camera shift. */
        int pastdx=0,pastdy=0,strong=-32768,along=-8192,align=-8192;
        int fixed=0,drift=0,mid=0,second=0,err=0,err2=0,sq=0,near=-8192;
        if(older && u>=44 && u<340 && v>=44 && v<212) {
            for (int j=-3;j<=3;j++) for(int i=-3;i<=3;i++) {
                int z=prev->heat[(v/4+j)*96+u/4+i];
                int d=0;
                for(int ty=-2;ty<=2;ty+=2)for(int tx=-2;tx<=2;tx+=2)
                    d+=bm_abs(im[(y+ty)*384+x+tx]-prev->pixels[(v+4*j+ty)*384+u+4*i+tx]);
                int s=z-2*d-16*(i*i+j*j);
                if(s>strong) { strong=s;pastdx=4*i;pastdy=4*j; }
            }
            int ax=u+ox,ay=v+oy,tx=ax+2*pastdx,ty=ay+2*pastdy;
            int cell=ty/4*96+tx/4;
            align=older->heat[ay/4*96+ax/4];
            along=older->heat[cell];
            for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)
                near=bm_max(near,older->heat[cell+96*j+i]);
            for(int j=-2;j<=2;j+=2)for(int i=-2;i<=2;i+=2) {
                int a=im[(y+j)*384+x+i],b=prev->pixels[(v+j)*384+u+i];
                int c=older->pixels[(ay+j)*384+ax+i],d=older->pixels[(ty+j)*384+tx+i];
                fixed+=c;drift+=d;mid+=bm_abs(b-c);second+=bm_abs(a-c);
                err+=bm_abs(a-d);err2+=bm_abs(b-older->pixels[(ay+pastdy+j)*384+ax+pastdx+i]);
            }
            sq=pastdx*pastdx+pastdy*pastdy;
        }
        *r++=strong;*r++=align;*r++=along;*r++=near;*r++=sq;
        *r++=center-fixed;*r++=center-drift;*r++=mid;*r++=second;
        *r++=err;*r++=err2;*r++=second-err;*r++=mid-delta;
        count++;
        }
    }
    return count;
}
#endif
