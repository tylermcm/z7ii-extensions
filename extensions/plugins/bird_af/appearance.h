/* SPDX-License-Identifier: MIT */
/* Measure local contrast, edge continuation and competing peaks without
 * encoding scene position. Only used for single-frame distant candidates. */
static void bf_appearance(const unsigned char *im,const int16_t *fine,const int16_t *body,
                          int x,int y,int *r)
{
    for(int step=1;step<=4;step*=2) {
        int low=255,high=0,center=0,ring=0,gx=0,gy=0,edge=0,variance=0;
        volatile int dir[8];
        for (int k=0;k<8;k++)dir[k]=0;
        for(int j=-3;j<=3;j++) for(int i=-3;i<=3;i++){
            int xx=bird_fixed_clamp(x+i*step,1,382),yy=bird_fixed_clamp(y+j*step,1,254);
            const unsigned char *q=im+yy*384+xx;
            int v=*q;
            if(i>=-1&&i<=1&&j>=-1&&j<=1) {
                if(v<low)low=v;
                if(v>high)high=v;
                center+=v;
            } else {
                ring+=v; variance+=v*v;
                gx+=v*i;gy+=v*j;
                edge+=__builtin_abs(q[1]-q[-1])+__builtin_abs(q[384]-q[-384]);
                int a=(j<-1?0:j>1?6:3)+(i<-1?0:i>1?2:1);
                dir[a>4?a-1:a]+=v;
            }
        }
        int dark=0,light=0;
        for(int i=0;i<8;i++){
            int v=dir[i]*9-center*((i&1)?6:4);
            if(v>48)dark++;
            if(v<-48)light++;
        }
        *r++=40*center-9*ring;*r++=high-low;*r++=__builtin_abs(gx);*r++=__builtin_abs(gy);
        *r++=edge;*r++=40*variance-ring*ring;*r++=dark;*r++=light;
    }
    int best=-8193,head=-8193,bmax=-8193,outer=-8193,sum=0,side=0;
    for(int j=-4;j<=4;j++)for(int i=-4;i<=4;i++){
        int u=bird_fixed_clamp(x/4+i,0,95),v=bird_fixed_clamp(y/4+j,0,63);
        const int16_t *p=fine+(v*96+u)*8;
        if(i>=-1&&i<=1&&j>=-1&&j<=1){
            if(p[4]>best){best=p[4];side=p[7];}
            if(*p>head)head=*p;
            int val=body[(v/2*48+u/2)*5];
            if(val>bmax)bmax=val;
        }else{
            if(p[4]>outer)outer=p[4];
            sum+=p[4];
        }
    }
    *r++=best;*r++=side;*r++=head;*r++=bmax;*r++=outer;*r++=best-outer;*r++=sum;
}
