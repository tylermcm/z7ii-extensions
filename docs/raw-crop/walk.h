/* Two steps instead of one pass: read_strip() only reads and notes where each kept row lies,
 * write_rows() only moves bits. Nothing is written before the whole strip has been checked. */
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
typedef u32 __attribute__((aligned(1),may_alias)) uw;
#if defined(__arm__)
static inline u32 rev(u32 v){__asm__("rev %0,%1":"=r"(v):"r"(v));return v;}
#else
static inline u32 rev(u32 v){return __builtin_bswap32(v);}
#endif
enum { KB=10 };  /* longest code word of all three unsplit trees: 8 (14 bit), 7 (12 bit), 10 (14 bit lossy) */
#ifndef KP
#define KP 0      /* index bits of the table that knows the length of two codes at once, 0 without it */
#endif
struct tab { u8 all[1u<<KB],word[1u<<KB],size[1u<<KB]; u32 code[16]; u8 clen[16];
#if KP
 u8 pair[1u<<KP];
#endif
};
struct kept { u32 start,end; s32 first[2]; };           /* bits after the first two codes, their new values */
struct crop { u32 width,rows,left,top,rw,rh; };
#ifdef ALIGNED
/* the strip starts on a word: two aligned words always give 32 valid bits */
static inline __attribute__((always_inline)) u32 peek(const u8*b,u32 p){const u32*q=(const u32*)(const void*)(b+(p>>5)*4);u32 s=p&31;return rev(q[0])<<s|rev(q[1])>>1>>(31-s);}
#else
static inline __attribute__((always_inline)) u32 peek(const u8*b,u32 p){return rev(*(const uw*)(b+(p>>3)))<<(p&7);}
#endif
/* n codes, lengths only. 25 bits are valid after peek, so a second code fits if the first has up to 15. */
static __attribute__((noinline)) u32 lengths(const struct tab*t,const u8*b,u32 p,u32 n)
{
#if KP
 const u8*T=t->all,*two=t->pair;
#define TWO { u32 w=peek(b,p),e=two[w>>(32-KP)]; if(__builtin_expect(!e,0)){ e=T[w>>(32-KB)]; p+=e; if(e>25-KB) w=peek(b,p); else w<<=e; e=T[w>>(32-KB)]; } p+=e; }
#else
 const u8*T=t->all;
#define TWO { u32 w=peek(b,p),e=T[w>>(32-KB)]; p+=e; if(__builtin_expect(e>25-KB,0)) w=peek(b,p); else w<<=e; p+=T[w>>(32-KB)]; }
#endif
 for(;n>=16;n-=16){TWO TWO TWO TWO TWO TWO TWO TWO}
 for(;n>=2;n-=2)TWO
 if(n)p+=T[peek(b,p)>>(32-KB)];
 return p;
}
static inline __attribute__((always_inline)) s32 value(const struct tab*t,const u8*b,u32*pp)
{
 u32 p=*pp,w=peek(b,p),i=w>>(32-KB),l=t->word[i],s=t->size[i];
 *pp=p+l+s;
 if(__builtin_expect(!s,0))return 0;
 if(__builtin_expect(l+s>25,0))w=peek(b,p+l); else w<<=l;
 s32 neg=~(s32)w>>31;                                    /* a leading 0 bit means a negative difference */
 return (s32)((((u32)w^(u32)neg)>>(32-s))^(u32)neg)-neg;
}
static __attribute__((noinline)) u32 sums(const struct tab*t,const u8*b,u32 p,u32 n,s32*h)
{ s32 a=h[0],c=h[1]; for(;n;n-=2){a+=value(t,b,&p);c+=value(t,b,&p);} h[0]=a;h[1]=c; return p; }
/* Returns the end of the strip in bits, or 0 when a value cannot be a pixel or the strip ends early. */
static __attribute__((noinline)) u32 read_strip(const struct tab*t,const u8*b,u32 limit,const struct crop*c,s32 v[2][2],struct kept*k)
{
 u32 p=0;
 for(u32 y=0;y<c->rows;y++){
  if(p>limit)return 0;
  s32*r=v[y&1]; r[0]+=value(t,b,&p); r[1]+=value(t,b,&p);
  if((u32)(r[0]|r[1])>16383)return 0;
  if(y-c->top<c->rh){
   s32 h[2]={r[0],r[1]}; p=sums(t,b,p,c->left,h);
   if((u32)(h[0]|h[1])>16383)return 0;
   k->first[0]=h[0];k->first[1]=h[1];k->start=p; p=lengths(t,b,p,c->rw-2);k->end=p;++k;
   p=lengths(t,b,p,c->width-c->left-c->rw);
  } else p=lengths(t,b,p,c->width-2);
 }
 return p;
}
struct bitout{ u8*o; u32 acc,have; };
static inline void put(struct bitout*s,u32 v,u32 n)
{ if(!n)return; u32 a=s->have+n; if(a<32){s->acc|=v<<(32-a);s->have=a;} else {a-=32; *(uw*)s->o=rev(s->acc|(v>>a)); s->o+=4; s->acc=a?v<<(32-a):0; s->have=a;} }
static __attribute__((noinline)) void copybits(struct bitout*s,const u8*b,u32 p,u32 end)
{
 if(end-p>=64){
  u32 lead=(32-((((u32)(uintptr_t)b&3)*8+p)&31))&31;
  if(lead){u32 k=lead>16?16:lead; put(s,peek(b,p)>>(32-k),k); p+=k; k=lead-k; if(k){put(s,peek(b,p)>>(32-k),k);p+=k;}}
  const u32*q=(const u32*)(const void*)(b+(p>>3)); u32 words=(end-p)>>5; p+=words<<5;
  u8*o=s->o; u32 acc=s->acc,h=s->have,l=32-h;
  if(h){ for(;words>=4;words-=4,q+=4,o+=16){ u32 a=rev(q[0]),c=rev(q[1]),d=rev(q[2]),e=rev(q[3]);
      ((uw*)o)[0]=rev(acc|a>>h);((uw*)o)[1]=rev(a<<l|c>>h);((uw*)o)[2]=rev(c<<l|d>>h);((uw*)o)[3]=rev(d<<l|e>>h);acc=e<<l; }
    for(;words;--words,o+=4){u32 a=rev(*q++);*(uw*)o=rev(acc|a>>h);acc=a<<l;} }
  else for(;words;--words,o+=4)*(uw*)o=*q++;
  s->o=o;s->acc=acc;
 }
 while(p<end){u32 k=end-p>16?16:end-p;put(s,peek(b,p)>>(32-k),k);p+=k;}
}
static void emit(struct bitout*s,const struct tab*t,s32 d)
{ u32 a=d<0?-d:d,l=a?32-__builtin_clz(a):0; put(s,t->code[l],t->clen[l]); if(l)put(s,(u32)(d<0?d+(s32)(1u<<l)-1:d),l); }
static __attribute__((noinline)) u32 write_rows(const struct tab*t,const u8*b,u8*to,const struct kept*k,u32 rows,s32 v[2][2])
{
 struct bitout s={to,0,0};
 for(u32 y=0;y<rows;y++,k++){ s32*o=v[y&1]; emit(&s,t,k->first[0]-o[0]);emit(&s,t,k->first[1]-o[1]);o[0]=k->first[0];o[1]=k->first[1];copybits(&s,b,k->start,k->end); }
 u8*e=s.o; for(u32 h=0;h<s.have;h+=8)*e++=s.acc>>(24-h);
 return (u32)(e-to);
}
static u32 tables(struct tab*t,const u8*tr)
{
 u32 c=0,k=16,at=0;
 for(u32 i=0;i<16;i++)t->clen[i]=0,t->code[i]=0;
 for(u32 l=1;l<=16;l++)for(u32 i=0;i<tr[l-1];i++){ if(l>KB)return 0; u32 s=tr[k++]; if(s>15)return 0; t->code[s]=c>>(KB-l);t->clen[s]=l;c+=1u<<(KB-l);
   for(u32 j=0;j<1u<<(KB-l);j++,at++){t->all[at]=l+s;t->word[at]=l;t->size[at]=s;} }
#if KP
 for(u32 i=0;i<1u<<KP;i++){ u32 e=t->all[i>>(KP-KB)],r=0; if(e<KP){ u32 x=((i<<e)&((1u<<KP)-1))>>(KP-KB); if(e+t->word[x]<=KP)r=e+t->all[x]; } t->pair[i]=r; }
#endif
 return at;
}
