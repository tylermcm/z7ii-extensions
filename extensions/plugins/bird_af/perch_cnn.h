/* SPDX-License-Identifier: MIT */
#include "perch_weights.h"
static _Alignas(4) int16_t bp_u[576],bp_v[968];
static int bp_dot(int sum,const int16_t *a,const int16_t *b,int len)
{
#if defined(__arm__)
    typedef uint32_t bp_word __attribute__((__may_alias__));
    const bp_word *x=(const bp_word *)a,*w=(const bp_word *)b;
    for (int i=0;i<len/2;i++) __asm__("smlad %0,%1,%2,%0" : "+r"(sum) : "r"(x[i]),"r"(w[i]));
#else
    for (int i=0;i<len;i++)sum+=a[i]*b[i];
#endif
    return sum;
}
static void bp_conv(const int16_t *in,int16_t *out,int width,int ch,int channels,const int16_t *weights,const int32_t *bias)
{
    for(int y=0;y+2<width;y+=2)for(int x=0;x+2<width;x+=2)for(int k=0;k<channels;k++){
        int sum=bias[k];
        for(int j=0;j<3;j++){
            const int16_t *a=in+((y+j)*width+x)*ch,*w=weights+(9*k+3*j)*ch;
            if(ch==1)sum+=a[0]*w[0]+a[1]*w[1]+a[2]*w[2];
            else sum=bp_dot(sum,a,w,3*ch);
        }
        *out++=bird_fixed_clamp((sum+2048)>>12,0,1536);
    }
}
static int bp_cnn(const uint8_t *p,int stride)
{
    int mean=0;
    for(int j=0;j<24;j++)for(int i=0;i<24;i++)mean+=p[j*stride+i];
    mean/=576;
    for(int j=0;j<24;j++)for(int i=0;i<24;i++)bp_u[24*j+i]=4*((int)p[j*stride+i]-mean);
    bp_conv(bp_u,bp_v,24,1,8,bp_w0,bp_b0);
    bp_conv(bp_v,bp_u,11,8,12,bp_w1,bp_b1);
    bp_conv(bp_u,bp_v,5,12,16,bp_w2,bp_b2);
    return (bp_dot(bp_b3[0],bp_v,bp_w3,64)+2048)>>12;
}
