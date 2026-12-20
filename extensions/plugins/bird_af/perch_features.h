/* SPDX-License-Identifier: MIT */
enum { BP_MAX=8, BP_N=78 };
struct bp_raw { int x,y,score; };
static void bp_features(const unsigned char *im,const int16_t *fine,const int16_t *body,
                        int x,int y,int *v)
{
    bf_appearance(im,fine,body,x,y,v);
    v+=31;
    for(int stride=2;stride<=6;stride+=2){
        int ring=0,total=0,hi=0,lo=255,core=0,mid=0,gx=0,gy=0,cross=0,diag=0;
        int axis[4]={0};
        for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
            int xx=x+i*stride,yy=y+j*stride;
            const unsigned char *p=im+yy*384+xx;
            int val=(p[0]+p[-1]+p[-384]+p[-385])>>2;
            if(i==0&&j==0)core=val;
            if(i>=-1&&i<=1&&j>=-1&&j<=1) {
                mid+=val;
                if(val>hi)hi=val;
                if(val<lo)lo=val;
            } else ring+=val;
            total+=val;
            gx+=i*val;gy+=j*val;cross+=i*j*val;diag+=(i*i-j*j)*val;
            if(i==0)axis[0]+=val;
            if(j==0)axis[1]+=val;
            if(i==j)axis[2]+=val;
            if(i==-j)axis[3]+=val;
        }
        int low=9999,high=-9999;
        for(int i=0;i<4;i++){
            int r=5*axis[i]-total;
            if(r<low)low=r;
            if(r>high)high=r;
        }
        *v++=core*16-ring;*v++=mid*16-ring*9;*v++=hi-lo;
        *v++=__builtin_abs(gx)+__builtin_abs(gy);
        *v++=__builtin_abs(cross)*2+__builtin_abs(diag);
        *v++=low;*v++=high;*v++=lo*16-ring;*v++=hi*16-ring;
    }
    for(int k=0;k<2;k++){
        int stride=k?8:4,w=384/4;
        if(k)w=48;
        int peak=-8193,sum=0,inner=0,outer=-8193,side=0,dx=0,dy=0;
        int u=k?x>>3:x>>2,t=k?y>>3:y>>2;
        const int16_t *map=k?body:fine;
        for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
            int xx=bird_fixed_clamp(u+i,0,w-1),yy=bird_fixed_clamp(t+j,0,k?31:63);
            const int16_t *p=map+(yy*w+xx)*(k?5:8);
            if(*p>peak) {peak=*p;side=p[3];dx=(xx*stride+stride/2)-x;dy=(yy*stride+stride/2)-y;}
            sum+=*p;
            if(i>=-1&&i<=1&&j>=-1&&j<=1)inner+=*p;
            else if(*p>outer)outer=*p;
        }
        *v++=peak; *v++=inner; *v++=sum; *v++=outer; *v++=peak-outer;
        *v++=side; *v++=dx*dx+dy*dy; *v++=peak*9-inner; *v++=inner*25-9*sum; *v++=__builtin_abs(dx);
    }
}
static int bp_peaks(const int16_t *fine,const struct z72_subject_af_roi *roi,struct bp_raw *out)
{
    int count=0;
    for(int by=0;by<64;by+=8)for(int bx=0;bx<96;bx+=8){
        int best=count<BP_MAX?-1800:out[BP_MAX-1].score,x=0,y=0;
        for(int j=by;j<by+8;j++)for(int i=bx;i<bx+8;i++) {
            const int16_t *p=fine+8*(96*j+i)+4;
            if(*p<=best)continue;
            int a=4*i+bird_direct_offset(p[1]),b=4*j+bird_direct_offset(p[2]);
            if(a<13 || b<13 || a>=371 || b>=243 || !z72_subject_af_contains(roi,a,b)) continue;
            x=a;y=b;best=*p;
        }
        if(!x)continue;
        int at=count;
        while(at && out[at-1].score<best) {
            if(at<BP_MAX)out[at]=out[at-1];
            at--;
        }
        out[at]=(struct bp_raw){x,y,best};
        if(count<BP_MAX)count++;
    }
    return count;
}
