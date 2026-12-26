/* Lossless crop of the embedded full JPEG in place, in the same two steps as the RAW strip:
 * step 1 reads every block and notes where each kept row lies, step 2 (first dry, then for real) moves bits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
struct huff { u8 len[65536],sym[65536]; u32 code[256]; u8 clen[256]; };
static struct huff H[4];           /* class*2+id */
struct in { const u8*b; u32 at,end; uint64_t acc; u32 have; int bad; };
static void fill(struct in*s){ while(s->have<=48){ u32 v=0; if(s->at<s->end){ v=s->b[s->at++]; if(v==255){ if(s->at<s->end&&s->b[s->at]==0)s->at++; else {s->at--; s->end=s->at; v=0; s->bad+=1;} } } else s->bad+=1; s->acc|=(uint64_t)v<<(56-s->have); s->have+=8; } }
static u32 look(struct in*s,u32 n){ if(s->have<n)fill(s); return (u32)(s->acc>>(64-n)); }
static void drop(struct in*s,u32 n){ s->acc<<=n; s->have-=n; }
static s32 dc(struct in*s,const struct huff*h){ u32 w=look(s,16),l=h->len[w],n=h->sym[w]; if(!l||n>11){s->bad=1<<20;return 0;} drop(s,l); if(!n)return 0; u32 v=look(s,n); drop(s,n); return v>>(n-1)?(s32)v:(s32)v-(1<<n)+1; }
static void ac(struct in*s,const struct huff*h){ for(u32 k=1;k<64;){ u32 w=look(s,16),l=h->len[w],y=h->sym[w],r=y>>4,n=y&15; if(!l||n>10||(!n&&r&&r!=15)){s->bad=1<<20;return;} drop(s,l); if(!n){ if(!r)return; k+=16; if(k>63){s->bad=1<<20;return;} continue; } k+=r+1; if(k>64){s->bad=1<<20;return;} look(s,n); drop(s,n); } }
struct pos { u32 at,bit; };         /* next byte to load and unread bits before it */
static struct pos where(const struct in*s){ return (struct pos){s->at,s->have}; }
static uint64_t bitpos(struct pos p,const u32*stuffed){ (void)stuffed; return 0; }
struct out { u8*o; u32 n,acc,have; };
static void put(struct out*s,u32 v,u32 n){ for(;n;){ u32 k=8-s->have; if(k>n)k=n; s->acc=(s->acc<<k)|((v>>(n-k))&((1u<<k)-1)); s->have+=k; n-=k; if(s->have==8){ if(s->o)s->o[s->n]=s->acc; s->n++; if(s->acc==255){ if(s->o)s->o[s->n]=0; s->n++; } s->acc=0; s->have=0; } } }
static void emit(struct out*s,const struct huff*h,s32 d){ u32 a=d<0?-d:d,n=0; while(a>>n)n++; put(s,h->code[n],h->clen[n]); if(n)put(s,(u32)(d<0?d+(1<<n)-1:d),n); }
/* A kept row is stored as: state before its first block, and for each block of the first MCU the bits after the DC code. */
struct row { struct in from[4]; u32 bits[4]; s32 dc[4]; struct in rest; uint64_t restbits; };
static uint64_t total(const struct in*s){ return 0; }
static u32 rd(const u8*b,u32 o){return b[o]|b[o+1]<<8|b[o+2]<<16|(u32)b[o+3]<<24;}
int main(int c,char**v){
 (void)c;(void)bitpos;(void)total;(void)where; FILE*f=fopen(v[1],"rb"); fseek(f,0,2); u32 size=ftell(f); rewind(f); u8*file=malloc(size+16); if(fread(file,1,size,f)!=size)return 1;
 u32 cw=atoi(v[2]),ch=atoi(v[3]),left=(8256-cw)/2,top=(5504-ch)/2; if((left|cw)&15||(top|ch)&7)return puts("not on a block edge"),1;
 u32 r=rd(file,4),subs=0,sub0; for(u32 i=0;i<(file[r]|file[r+1]<<8);i++)if((file[r+2+12*i]|file[r+3+12*i]<<8)==0x14a)subs=rd(file,r+10+12*i); sub0=rd(file,subs);
 u32 at=0,len=0; for(u32 i=0;i<file[sub0];i++){u32 e=sub0+2+12*i,t=file[e]|file[e+1]<<8; if(t==0x201)at=rd(file,e+8); if(t==0x202)len=rd(file,e+8);}
 u8*j=file+at; u32 p=2,sof=0; u8 dt[3],at_[3];
 for(;;){ u32 m=j[p+1],L=j[p+2]<<8|j[p+3]; if(j[p]!=255)return 2;
  if(m==0xc4) for(u32 q=p+4;q<p+2+L;){ struct huff*h=&H[(j[q]>>4)*2+(j[q]&15)]; u32 code=0,k=q+17; for(u32 l=1;l<=16;l++,code<<=1)for(u32 i=0;i<j[q+l];i++,code++){ u32 s=j[k++]; h->code[s]=code;h->clen[s]=l; for(u32 x=0;x<1u<<(16-l);x++){h->len[(code<<(16-l))+x]=l;h->sym[(code<<(16-l))+x]=s;} } q=k; }
  if(m==0xc0)sof=p; if(m==0xda){ for(int i=0;i<3;i++){dt[i]=j[p+6+2*i]>>4;at_[i]=j[p+6+2*i]&15;} p+=2+L; break;} p+=2+L; }
 u32 data=p,H8=(j[sof+5]<<8|j[sof+6]),W8=(j[sof+7]<<8|j[sof+8]); if(W8!=8256||H8!=5504)return puts("not the full size"),3;
 struct in s={j,data,len-2,0,0,0}; s32 pred[3]={0}; static const u8 comp[4]={0,0,1,2};
 u32 x0=left/16,x1=x0+cw/16,y0=top/8,y1=y0+ch/8; struct row*R=calloc(ch/8,sizeof*R); uint64_t blocks=0;
 /* count bits by a second state: consumed bits = loaded*8-have, stuffing excluded by counting drops */
 for(u32 y=0;y<688;y++)for(u32 x=0;x<516;x++){ int keep=y>=y0&&y<y1&&x>=x0&&x<x1; struct row*k=keep?&R[y-y0]:0;
   if(k&&x==x0+1)k->rest=s;
   for(int b=0;b<4;b++){ int q=comp[b]; pred[q]+=dc(&s,&H[dt[q]]); if(k&&x==x0){k->from[b]=s;k->dc[b]=pred[q];} ac(&s,&H[2+at_[q]]); if(s.bad>=1<<20)return puts("bad code"),4; if(k&&x==x0)k->bits[b]=0; blocks++; }
   }
 fill(&s); u32 left_bytes=len-2-(s.at>len-2?len-2:s.at);
 printf("%s: %u bytes, %llu blocks, unread bytes %u, spare bits %u; ",v[1]+strlen(v[1])-11,len,(unsigned long long)blocks,left_bytes,s.have&7);
 /* step 2: walk the noted rows again. Block ends are found with the same tables, so only the DC codes of the first MCU change. */
 for(int dry=1;dry>=0;dry--){ struct out o={dry?0:j+data,0,0,0}; s32 last[3]={0}; u32 gap=~0u;
  for(u32 y=0;y<ch/8;y++){ struct row*k=&R[y]; struct in t;
   s32 cur[3]; for(int b=0;b<4;b++){ int q=comp[b]; t=k->from[b]; emit(&o,&H[dt[q]],k->dc[b]-last[q]); last[q]=k->dc[b]; cur[q]=k->dc[b];
     for(u32 z=1;z<64;){ u32 w=look(&t,16),l=H[2+at_[q]].len[w],sy=H[2+at_[q]].sym[w],n=sy&15; put(&o,w>>(16-l),l); drop(&t,l); if(!n){ if(!(sy>>4))break; z+=16; continue;} z+=(sy>>4)+1; put(&o,look(&t,n),n); drop(&t,n);} }
   t=k->rest; for(u32 x=1;x<cw/16;x++)for(int b=0;b<4;b++){ int q=comp[b]; u32 w=look(&t,16),l=H[dt[q]].len[w],n=H[dt[q]].sym[w]; put(&o,w>>(16-l),l); drop(&t,l); if(n){u32 vv=look(&t,n);put(&o,vv,n);drop(&t,n);cur[q]+=vv>>(n-1)?(s32)vv:(s32)vv-(1<<n)+1;}
     for(u32 z=1;z<64;){ w=look(&t,16);l=H[2+at_[q]].len[w];u32 sy=H[2+at_[q]].sym[w];n=sy&15; put(&o,w>>(16-l),l); drop(&t,l); if(!n){ if(!(sy>>4))break; z+=16; continue;} z+=(sy>>4)+1; put(&o,look(&t,n),n); drop(&t,n);} }
   last[0]=cur[0];last[1]=cur[1];last[2]=cur[2]; u32 g=t.at-8-(data+o.n); if(g<gap)gap=g; }
  if(o.have)put(&o,(1u<<(8-o.have))-1,8-o.have); if(dry){printf("cropped data %u bytes, output stays at least %u bytes behind the input; ",o.n,gap); if((s32)gap<16)return puts("would overtake"),5; continue;}
  j[data+o.n]=255;j[data+o.n+1]=0xd9; j[sof+5]=ch>>8;j[sof+6]=ch;j[sof+7]=cw>>8;j[sof+8]=cw; u32 n=data+o.n+2; printf("JPEG %u\n",n); f=fopen(v[4],"wb"); fwrite(j,1,n,f); fclose(f); }
 return 0; }
