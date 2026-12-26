/* SPDX-License-Identifier: MIT */
#include "enlarge.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define INLINE static inline __attribute__((always_inline))
#define UNROLL _Pragma("clang loop unroll(full)")
#define UNROLL_4 _Pragma("clang loop unroll_count(4)")

enum {
    WIDEST=1280, TALLEST=960,
    MARGIN=64,          /* Room for the parts of a group that lie outside the picture. */
    IN_WORDS=8, OUT_WORDS=11, TAG_WORDS=8, BURST=16,
    BLACK=0x10101010, NO_ROW=0xffff,
    CACHE_STEP=0x40000  /* Native code treats the whole cache from some size on. Stay below it. */
};
#define NEUTRAL 0x80808080u

/* One source row, already as wide as the screen. A row is kept as long as the
 * rows next to it on the screen may need it. */
struct line { _Alignas(64) u32 words[(WIDEST+2*MARGIN)/4]; };
enum { MIDDLE=2, LINES };
static struct line lines[LINES],input;
static u32 line_row[LINES];
static _Alignas(64) u32 mixed[WIDEST/4],empty[WIDEST/4];

/* The first pixels of an enlarged frame. They look black. A new camera frame
 * overwrites them, and no picture has exactly these values. */
static const _Alignas(64) u32 tag[TAG_WORDS]={
    0x10111110,0x11101011,0x10101111,0x11111010,0x10111010,0x11101110,0x10101110,0x11101010
};

/* The average of four bytes each, rounded down. This integer instruction
 * needs no floating point or NEON registers, which other tasks may be using. */
INLINE u32 between(u32 a,u32 b)
{
    u32 result;
    __asm__("uhadd8 %0,%1,%2" : "=r"(result) : "r"(a),"r"(b));
    return result;
}

/* Half way to the next pixel. A pixel is one byte of Y or two bytes of UV. */
INLINE u32 halfway(const u32 *s,u32 bits) { return between(s[0],(s[0]>>bits)|(s[1]<<(32u-bits))); }

/* One word becomes two. */
INLINE void group_2_1(const u32 *s,u32 *out,u32 bytes,int smooth)
{
    const u32 a=s[0],b=smooth ? halfway(s,8u*bytes) : a;
    if (bytes==2u) {
        out[0]=(a&0xffffu)|(b<<16);
        out[1]=(a>>16)|(b&0xffff0000u);
    } else {
        out[0]=(a&0xffu)|((b&0xffu)<<8)|((a&0xff00u)<<8)|((b&0xff00u)<<16);
        out[1]=((a>>16)&0xffu)|((b>>8)&0xff00u)|((a>>8)&0xff0000u)|(b&0xff000000u);
    }
}

/* Eight pixels become eleven, here for eight words. The tables name the pixel
 * for each of the eleven, the first one in half pixels. */
INLINE void group_11_8(const u32 *s,u32 *out,u32 bytes,int smooth)
{
    static const unsigned char halves[OUT_WORDS]={0,1,3,4,6,7,8,10,11,13,14};
    static const unsigned char nearest[OUT_WORDS]={0,1,1,2,3,4,4,5,6,6,7};
    const u32 mask=bytes==1u ? 0xffu : 0xffffu,per_word=4u/bytes;
    u32 half[IN_WORDS];
    if (smooth) { UNROLL for (u32 i=0;i<IN_WORDS;++i) half[i]=halfway(s+i,8u*bytes); }
    UNROLL for (u32 w=0;w<OUT_WORDS;++w) {
        u32 word=0;
        UNROLL for (u32 i=0;i<4u/bytes;++i) {
            const u32 k=w*per_word+i,at=smooth ? halves[k%OUT_WORDS] : 2u*nearest[k%OUT_WORDS];
            const u32 pixel=8u*(k/OUT_WORDS)+at/2u;
            const u32 value=smooth && (at&1u) ? half[pixel/per_word] : s[pixel/per_word];
            word|=((value>>(8u*bytes*(pixel%per_word)))&mask)<<(8u*bytes*i);
        }
        out[w]=word;
    }
}

INLINE void widen(const struct enlarge_shape *s,const u32 *in,u32 *out,u32 count,u32 bytes,int smooth)
{
    if (s->num==2u) {
        UNROLL_4 for (u32 i=0;i<count;++i) group_2_1(in+i,out+2u*i,bytes,smooth);
    } else {
        for (;count;--count,in+=IN_WORDS,out+=OUT_WORDS) group_11_8(in,out,bytes,smooth);
    }
}

static __attribute__((noinline)) void widen_y(const struct enlarge_shape *s,const u32 *in,u32 *out,u32 count,int smooth)
{
    if (smooth) widen(s,in,out,count,1,1);
    else widen(s,in,out,count,1,0);
}

static __attribute__((noinline)) void widen_uv(const struct enlarge_shape *s,const u32 *in,u32 *out,u32 count,int smooth)
{
    if (smooth) widen(s,in,out,count,2,1);
    else widen(s,in,out,count,2,0);
}

/* Reading uncached memory takes most of the time. 32 bytes at a time need half
 * as many reads as the native copy. For addresses and sizes in steps of 16. */
static void copy(u32 to,u32 from,u32 bytes)
{
    __asm__ volatile(
        "subs %2,%2,#32\n"
        "blo 2f\n"
        "1: ldmia %1!,{r3-r6,r8-r11}\n"
        "stmia %0!,{r3-r6,r8-r11}\n"
        "subs %2,%2,#32\n"
        "bhs 1b\n"
        "2: adds %2,%2,#32\n"
        "beq 3f\n"
        "ldmia %1!,{r3-r6}\n"
        "stmia %0!,{r3-r6}\n"
        "3:"
        : "+&r"(to),"+&r"(from),"+&r"(bytes)
        : : "r3","r4","r5","r6","r8","r9","r10","r11","cc","memory");
}

/* The camera wrote this memory, or the display will read it. */
static void cache_range(u32 function,u32 address,u32 bytes)
{
    for (u32 at=0;at<bytes;at+=CACHE_STEP)
        CALL(function,void,u32,u32)(address+at,bytes-at<CACHE_STEP ? bytes-at : (u32)CACHE_STEP);
}

struct plane { u32 address,pitch,rows,edge,fill; int chroma,smooth; };

/* Groups lie evenly around the middle of the picture. Their number is even,
 * so that both ends fall on whole words. */
static __attribute__((target("hwdiv"))) void load(const struct enlarge_shape *s,const struct plane *p,u32 slot,u32 row)
{
    const int twice=s->num==2u;
    const u32 count=twice ? s->width/8u : (s->width/(4u*OUT_WORDS)+2u)&~1u;
    const u32 bytes=count*(twice ? 4u : 4u*IN_WORDS),at=(s->width-bytes)/2u,skip=at&(BURST-1u);
    const int start=((int)s->width-(int)(count*(twice ? 8u : 4u*OUT_WORDS)))/2;
    u32 *line=lines[slot].words+MARGIN/4,*out=line+start/4;
    const u32 *in=input.words+skip/4u;
    copy((u32)input.words,p->address+row*p->pitch+at-skip,(skip+bytes+4u+BURST-1u)&~(BURST-1u));
    if (p->chroma) widen_uv(s,in,out,count,p->smooth);
    else widen_y(s,in,out,count,p->smooth);
    for (u32 i=0;i<s->side/4u;++i) line[i]=line[s->width/4u-1u-i]=p->fill;
    line_row[slot]=row;
}

/* `keep` is the other row the caller needs at the same time. */
static const u32 *source(const struct enlarge_shape *s,const struct plane *p,u32 row,u32 keep)
{
    u32 slot=0;
    while (slot<LINES && line_row[slot]!=row) ++slot;
    if (slot==LINES) {
        slot=line_row[0]==keep;
        load(s,p,slot,row);
    }
    return lines[slot].words+MARGIN/4;
}

/* Which source row belongs to this row, in half rows. */
static __attribute__((target("hwdiv"))) u32 row_for(const struct enlarge_shape *s,const struct plane *p,u32 row)
{
    const int from_middle=(int)(2u*row+1u-p->rows)*(int)s->den;
    if (p->smooth) return (u32)(2*from_middle+(int)((2u*p->rows-1u)*s->num))/(2u*s->num);
    return (u32)(from_middle+(int)(p->rows*s->num))/(2u*s->num)*2u;
}

static void put_row(const struct enlarge_shape *s,const struct plane *p,u32 row)
{
    const u32 *line=empty;
    if (row>=p->edge && row<p->rows-p->edge) {
        const u32 twice=row_for(s,p,row),from=twice/2u;
        line=source(s,p,from,from+1u);
        if (twice&1u) {
            const u32 *next=source(s,p,from+1u,from);
            /* The width is a multiple of four words. */
            for (u32 i=0;i<s->width/4u;i+=4u) { UNROLL for (u32 k=i;k<i+4u;++k) mixed[k]=between(line[k],next[k]); }
            line=mixed;
        }
    }
    copy(p->address+row*p->pitch,(u32)line,s->width);
}

/* In the upper half each row comes from a lower one, so going down reads it
 * before it is overwritten. The lower half is the same from the other end. */
static void enlarge_plane(const struct enlarge_shape *s,const struct plane *p)
{
    const u32 half=(p->rows+1u)/2u,first=row_for(s,p,half)/2u;
    for (u32 i=0;i<LINES;++i) line_row[i]=NO_ROW;
    for (u32 i=0;i<s->width/4u;++i) empty[i]=p->fill;
    /* The one row that both halves can need. */
    if (first<half) load(s,p,MIDDLE,first);
    for (u32 row=0;row<half;++row) put_row(s,p,row);
    for (u32 row=p->rows;row-->half;) put_row(s,p,row);
}

int enlarge_frame(const struct enlarge_shape *s,u32 y,u32 uv,int smooth,int cached)
{
    enum { FORGET=0x1034fa29u, WRITE_BACK=0x1034f9edu };
    const u32 bytes=s->height*s->pitch;
    const u32 y_start=y+s->top*s->pitch,uv_start=uv+s->top/2u*s->pitch,corner=y_start+s->left;
    if (cached) {
        cache_range(FORGET,y_start,bytes);
        cache_range(FORGET,uv_start,bytes/2u);
    }
    copy((u32)input.words,corner,sizeof(tag));
    u32 differ=0;
    for (u32 i=0;i<TAG_WORDS;++i) differ|=input.words[i]^tag[i];
    if (!differ) return 0;
    const struct plane luma={corner,s->pitch,s->height,s->edge,BLACK,0,smooth};
    const struct plane chroma={uv_start+s->left,s->pitch,s->height/2u,s->edge/2u,NEUTRAL,1,smooth};
    enlarge_plane(s,&luma);
    enlarge_plane(s,&chroma);
    copy(corner,(u32)tag,sizeof(tag));
    if (cached) {
        cache_range(WRITE_BACK,y_start,bytes);
        cache_range(WRITE_BACK,uv_start,bytes/2u);
    }
    __asm__ volatile("dsb sy" ::: "memory");
    return 1;
}

u32 enlarge_intact(const struct enlarge_shape *s,u32 y)
{
    const u32 corner=y+s->top*s->pitch+s->left;
    u32 differ=0;
    for (u32 i=0;i<TAG_WORDS;++i) differ|=((const volatile u32 *)corner)[i]^tag[i];
    const u32 last=*(const volatile u32 *)(corner+(s->height-1u)*s->pitch+s->width/2u);
    return (differ ? 0u : 1u)|(!s->edge || last==BLACK ? 2u : 0u);
}

int enlarge_shape(struct enlarge_shape *shape,u32 pitch,u32 size,u32 corner,int twice,u32 kept,u32 whole)
    __attribute__((target("hwdiv")));
int enlarge_shape(struct enlarge_shape *shape,u32 pitch,u32 size,u32 corner,int twice,u32 kept,u32 whole)
{
    const u32 width=(u16)size,height=size>>16,left=(u16)corner,top=corner>>16;
    const u32 num=twice ? 2u : 11u,den=twice ? 1u : 8u;
    if (width<480u || width>WIDEST || height<240u || height>TALLEST || pitch>4096u || left+width>pitch ||
        (width&15u) || (left&15u) || (pitch&63u) || (height&1u) || (top&1u) || !(u16)whole || !(whole>>16)) return 0;
    /* What the photo keeps, on the enlarged picture. */
    const u32 across=width*(u16)kept/(u16)whole*num/den,down=height*(kept>>16)/(whole>>16)*num/den;
    if (across*10u<width*9u || down*10u<height*9u) return 0;
    shape->pitch=pitch;
    shape->left=left;
    shape->top=top;
    shape->width=width;
    shape->height=height;
    shape->num=num;
    shape->den=den;
    shape->side=across<width ? ((width-across)/2u+2u)&~3u : 0;
    shape->edge=down<height ? ((height-down)/2u+1u)&~1u : 0;
    return 1;
}
