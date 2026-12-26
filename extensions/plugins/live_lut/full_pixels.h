/* SPDX-License-Identifier: MIT */
#ifndef Z72_FULL_PIXELS_H
#define Z72_FULL_PIXELS_H
#include "lut_peer.h"
/* Y3D3 has eight 10-byte blocks per chroma pair. The three low
 * halfwords share one extension byte (2, 3 and 3 high bits). */
typedef uint16_t __attribute__((may_alias)) full_pair;
static const full_pair *wide_refs;
static const unsigned char *wide_high,*wide_samples;

static inline unsigned wide_id(const full_pair *block,unsigned channel)
{
    unsigned high=block[1]>>8;
    unsigned bits=channel==0 ? high&3u : channel==1 ? (high>>2)&7u : high>>5;
    return block[2+channel]|(bits<<16);
}

static inline unsigned wide_part(const full_pair *refs,const unsigned char *high,
                                 unsigned id,unsigned part)
{
    return refs[id*4+part]|(((high[id]>>(2*part))&3u)<<16);
}

static inline unsigned wide_delta(const full_pair *block,unsigned c,unsigned y)
{
    unsigned part=wide_part(wide_refs,wide_high,wide_id(block,c),(y>>3)&3u);
    return wide_samples[part*8+(y&7u)];
}

/* Deltas wrap independently within each byte. */
static inline uint32_t add_delta(uint32_t base,uint32_t delta)
{
#if defined(__arm__)
    uint32_t output;
    __asm__("uadd8 %0,%1,%2" : "=r"(output) : "r"(base),"r"(delta));
    return output&0xffffffu;
#else
    return ((base+delta)&0xffu) | (((base&0xff00u)+(delta&0xff00u))&0xff00u)
           | (((base&0xff0000u)+(delta&0xff0000u))&0xff0000u);
#endif
}

static inline uint32_t compact_pixel(const uint32_t *table,const uint32_t *column,unsigned y)
{
    const uint32_t *block=column+2*(y>>5);
    uint32_t base=block[0];
    uint32_t ids=block[1];
    const unsigned char *patterns=(const unsigned char *)(table+DIRECTORY_WORDS)+(y&31u);
    unsigned iy=(base>>24)|((ids&15u)<<8);
    unsigned ib=Y_PATTERNS+((ids>>4)&16383u);
    unsigned ir=Y_PATTERNS+C_PATTERNS+(ids>>18);
    uint32_t delta=patterns[iy*32]|(patterns[ib*32]<<8)|(patterns[ir*32]<<16);
    return add_delta(base,delta);
}

static inline uint32_t full_pixel(const uint32_t *table,const uint32_t *column,unsigned y)
{
    uint32_t base,delta;
    if(wide_refs) {
        const full_pair *block=(const full_pair *)column+5*(y>>5);
        base=block[0]|((uint32_t)block[1]<<16);
        delta=wide_delta(block,0,y)|(wide_delta(block,1,y)<<8)|(wide_delta(block,2,y)<<16);
    } else {
        return compact_pixel(table,column,y);
    }
    return add_delta(base,delta);
}

/* Four consecutive groups share the same three dictionary IDs. Resolve
 * the three part pointers once per eight samples when expanding a row. */
static void unpack_parts(uint32_t *row,const uint32_t *column,const full_pair *refs,
                         const unsigned char *high,const unsigned char *samples)
{
    const full_pair *block=(const full_pair *)column;
    for(unsigned n=0;n<8;++n,block+=5) {
        uint32_t base=block[0]|((uint32_t)block[1]<<16);
        unsigned y=wide_id(block,0),u=wide_id(block,1),v=wide_id(block,2);
        for(unsigned k=0;k<4;++k) {
            const unsigned char *a=samples+8*wide_part(refs,high,y,k);
            const unsigned char *b=samples+8*wide_part(refs,high,u,k);
            const unsigned char *c=samples+8*wide_part(refs,high,v,k);
            for(unsigned i=0;i<8;++i)
                *row++=add_delta(base,a[i]|(b[i]<<8)|(c[i]<<16));
        }
    }
}

static void unpack_wide(uint32_t *row,const uint32_t *column)
{
    unpack_parts(row,column,wide_refs,wide_high,wide_samples);
}

/* Direct row pointers remove the per-pair range and stride arithmetic. */
static const uint32_t *fast_column[65536];

static inline const uint32_t *full_column(const uint32_t *table,unsigned chroma)
{
    return wide_refs ? table+4+20*chroma : table+COLUMN_WORDS*chroma;
}

enum { DIRECT_BYTES=256*256*256*4, PARTIAL_BYTES=64*64*256*4 };

static uint32_t *expanded;
static unsigned cache_edge=CACHE_EDGE;

/* Run once per processor after the compressed buffer has been secured.
 * RTOS ref_mpl returns exinf, waiters, free bytes and largest extent.
 * Keep the allocation through power-off, reusing it across LUT changes. */
static void reserve_columns(void)
{
#ifdef Z72_SUBJECT_AF_SLAVE
    const unsigned pools=0xc167b6b8u,ref=0x100361ecu,alloc=0x10069db9u;
#else
    const unsigned pools=0xb1f7cbacu,ref=0x10104788u,alloc=0x1034fe31u;
#endif
    uint32_t available[2]={0},largest[2]={0};
    for(unsigned i=0;i<2;++i) {
        const volatile uint32_t *pool=(const void *)(uintptr_t)(pools+20*i);
        uint32_t info[4];
        if((int)pool[0]<=0 || ((int (*)(uint32_t,uint32_t *))(uintptr_t)ref)(pool[0],info) ||
           info[3]>info[2] || info[2]>pool[1]) continue;
        largest[i]=info[3];
        /* Keep the original headroom for other master tasks. */
        unsigned keep=4u<<20;
#ifndef Z72_SUBJECT_AF_SLAVE
        if(i==1) keep+=WIDE_LIMIT+127;
#endif
        if(!info[1] && info[2]>keep) available[i]=info[2]-keep;
    }
    for(unsigned bytes=DIRECT_BYTES;bytes>=PARTIAL_BYTES;bytes>>=4) {
        for(unsigned i=0;i<2;++i) {
            unsigned request=bytes+63+(bytes==PARTIAL_BYTES ? 64*64*8*4 : 0);
            if(largest[i]<request || available[i]<request) continue;
            uintptr_t raw=((uintptr_t (*)(unsigned,unsigned))(uintptr_t)alloc)(request,i);
            if(!raw) continue;
            expanded=(void *)((raw+63)&~(uintptr_t)63);
            cache_edge=bytes==DIRECT_BYTES ? 256 : 64;
            return;
        }
    }
}

enum { STRIDE=256+8 };
static _Alignas(64) uint32_t neutral[CACHE_EDGE*CACHE_EDGE*STRIDE];

static void full_expand(uint32_t *table,unsigned bytes)
{
    wide_refs=0;
    if(bytes!=FULL_BYTES) {
        wide_refs=(const full_pair *)(table+WIDE_DIRECTORY/4);
        wide_high=(const unsigned char *)(wide_refs+4*table[0]);
        wide_samples=wide_high+table[0];
    }
    unsigned edge=cache_edge;
    unsigned low=128-edge/2;
    for(unsigned cr=low;cr<low+edge;++cr) {
        for(unsigned cb=low;cb<low+edge;++cb) {
            const uint32_t *column=full_column(table,cb+256*cr);
            unsigned index=(cr-low)*edge+cb-low;
            /* Offset neighboring columns by a cache line on the partial path. */
            uint32_t *row=expanded ? expanded+index*(edge==256 ? 256 : STRIDE) : neutral+index*STRIDE;
            if(wide_refs) unpack_wide(row,column);
            else for(unsigned y=0;y<256;++y) row[y]=full_pixel(table,column,y);
            fast_column[cb+256*cr]=row;
        }
    }
}

typedef uint32_t __attribute__((may_alias)) full_word;

static inline uint32_t rounded_uv(uint32_t left,uint32_t right)
{
#if defined(__arm__)
    /* Complemented halving subtract rounds up. Undo the sign bias after
     * packing the two UV pairs into one word. */
    uint32_t value;
    __asm__("uhsub8 %0,%1,%2" : "=r"(value) : "r"(left),"r"(~right));
    return value>>8;
#else
    uint32_t a=left>>8,b=right>>8;
    return (((a&255u)+(b&255u)+1)/2+(((a>>8)+(b>>8)+1)/2)*256)^0x8080u;
#endif
}

static inline void full_one_pair(unsigned char *y,unsigned char *uv,const uint32_t *table)
{
    unsigned chroma=*(const full_pair *)uv;
    const uint32_t *row=fast_column[chroma];
    const uint32_t *column=full_column(table,chroma);
    uint32_t left=row ? row[y[0]] : full_pixel(table,column,y[0]);
    uint32_t right=row ? row[y[1]] : y[0]==y[1] ? left : full_pixel(table,column,y[1]);
    *(full_pair *)y=(left&255u)|(right<<8);
    *(full_pair *)uv=(full_pair)(rounded_uv(left,right)^0x8080u);
}

static uint32_t direct_ready,direct_readers;

/* Pin once per strip, including across all 128-pixel tiles. */
static inline uint32_t pin_lookup(void)
{
    uint32_t alias=__atomic_load_n(&direct_ready,__ATOMIC_SEQ_CST);
    if(alias) {
        __atomic_add_fetch(&direct_readers,1,__ATOMIC_SEQ_CST);
        alias=__atomic_load_n(&direct_ready,__ATOMIC_SEQ_CST);
        if(!alias) __atomic_sub_fetch(&direct_readers,1,__ATOMIC_SEQ_CST);
    }
    return alias;
}

static inline void unpin_lookup(uint32_t alias)
{
    if(alias) {
        __atomic_sub_fetch(&direct_readers,1,__ATOMIC_SEQ_CST);
    }
}

/* Process complete quartets only. Load both chroma columns before
 * the four independent LUT reads and merge Y with three bit inserts.
 * UV stays in bits 8..23 until both rounded pairs are ready. */
#if defined(__arm__)
static inline void direct_quartets(unsigned char *y,unsigned char *uv,unsigned bytes,const uint32_t *base)
{
    uint32_t a,b,p0,p1,p2,p3;
    __asm__ volatile(
        "1: ldrh %[a],[%[uv]]\n"
        "ldrh %[b],[%[uv],#2]\n"
        "ldrb %[p0],[%[y]]\n"
        "ldrb %[p2],[%[y],#2]\n"
        "add.w %[a],%[base],%[a],lsl #10\n"
        "add.w %[b],%[base],%[b],lsl #10\n"
        "ldrb %[p1],[%[y],#1]\n"
        "ldrb %[p3],[%[y],#3]\n"
        "ldr %[p0],[%[a],%[p0],lsl #2]\n"
        "ldr %[p2],[%[b],%[p2],lsl #2]\n"
        "ldr %[p1],[%[a],%[p1],lsl #2]\n"
        "ldr %[p3],[%[b],%[p3],lsl #2]\n"
        "mvn %[a],%[p1]\n"
        "mvn %[b],%[p3]\n"
        "uhsub8 %[a],%[p0],%[a]\n"
        "uhsub8 %[b],%[p2],%[b]\n"
        "bfi %[p0],%[p1],#8,#8\n"
        "lsl %[b],%[b],#8\n"
        "bfi %[p0],%[p2],#16,#8\n"
        "pkhtb %[a],%[b],%[a],asr #8\n"
        "bfi %[p0],%[p3],#24,#8\n"
        "eor %[a],%[a],#0x80808080\n"
        "str %[p0],[%[y]],#4\n"
        "str %[a],[%[uv]],#4\n"
        "subs %[n],%[n],#4\n"
        "bne 1b"
        : [y] "+&r"(y),[uv] "+&r"(uv),[n] "+&r"(bytes),
          [a] "=&r"(a),[b] "=&r"(b),[p0] "=&r"(p0),[p1] "=&r"(p1),
          [p2] "=&r"(p2),[p3] "=&r"(p3)
        : [base] "r"(base) : "memory","cc");
}
#endif

static inline uint32_t mix_pair(uint32_t original,uint32_t graded,unsigned weight)
{
    /* Two byte lanes fit in separate halfwords, including rounding. */
    uint32_t mixture=original*(LUT_WEIGHT_FULL-weight)+graded*weight+0x00800080u;
    return ((mixture>>8)&255u)|((mixture>>16)&0xff00u);
}

static inline void mix_lookup_row(unsigned char *y,unsigned char *uv,unsigned width,
                                  const uint32_t *table,const uint32_t *direct,unsigned weight)
{
    for(unsigned x=0;x<width;x+=2) {
        unsigned chroma=*(const full_pair *)(uv+x);
        const uint32_t *row=direct ? direct+256u*chroma : fast_column[chroma];
        unsigned y0=y[x],y1=y[x+1];
        const uint32_t *column=row ? 0 : full_column(table,chroma);
        uint32_t left=row ? row[y0] : full_pixel(table,column,y0);
        uint32_t right=row ? row[y1] : y0==y1 ? left : full_pixel(table,column,y1);
        uint32_t color=rounded_uv(left,right)^0x8080u;
        *(full_pair *)(y+x)=mix_pair(y0|(y1<<16),(left&255u)|((right&255u)<<16),weight);
        *(full_pair *)(uv+x)=mix_pair((chroma&255u)|((chroma&0xff00u)<<8),
                                       (color&255u)|((color&0xff00u)<<8),weight);
    }
}

static inline void lookup_row(unsigned char *y,unsigned char *uv,unsigned width,const uint32_t *table,
                              uint32_t alias,unsigned weight)
{
    if(weight<LUT_WEIGHT_FULL) {
        if(weight) {
            const uint32_t *direct=alias ? (const uint32_t *)(uintptr_t)alias :
                cache_edge==256 ? expanded : 0;
            mix_lookup_row(y,uv,width,table,direct,weight);
        }
        return;
    }
    if(alias || cache_edge==256) {
        const uint32_t *base=alias ? (const uint32_t *)(uintptr_t)alias : expanded;
        if(!(((uintptr_t)y|(uintptr_t)uv)&3u)) {
#if defined(__arm__)
            unsigned bytes=width&~3u;
            if(bytes) direct_quartets(y,uv,bytes,base);
            y+=bytes;
            uv+=bytes;
            width-=bytes;
#else
            while(width>=4) {
                uint32_t chroma=*(const full_word *)uv,luma=*(const full_word *)y;
                const uint32_t *a=base+256u*(chroma&65535u);
                const uint32_t *b=base+256u*(chroma>>16);
                uint32_t p0=a[luma&255u],p2=b[(luma>>16)&255u];
                uint32_t p1=a[(luma>>8)&255u],p3=b[luma>>24];
                uint32_t ab=rounded_uv(p0,p1),cd=rounded_uv(p2,p3);
                *(full_word *)y=(p0&255u)|((p1&255u)<<8)|((p2&255u)<<16)|(p3<<24);
                *(full_word *)uv=((ab&65535u)|(cd<<16))^0x80808080u;
                y+=4;
                uv+=4;
                width-=4;
            }
#endif
        }
        for(unsigned x=0;x<width;x+=2) {
            const uint32_t *row=base+256u*(*(const full_pair *)(uv+x));
            uint32_t a=row[y[x]],b=row[y[x+1]];
            *(full_pair *)(y+x)=(full_pair)((a&255u)|(b<<8));
            *(full_pair *)(uv+x)=(full_pair)(rounded_uv(a,b)^0x8080u);
        }
        return;
    }
    /* Four-byte steps preserve alignment even across dictionary misses. */
    if(!(((uintptr_t)y|(uintptr_t)uv)&3u)) {
        while(width>=4) {
            uint32_t chroma=*(const full_word *)uv;
            const uint32_t *a=fast_column[chroma&65535u];
            const uint32_t *b=fast_column[chroma>>16];
            if(a && b) {
                uint32_t luma=*(const full_word *)y;
                uint32_t p0=a[luma&255u],p2=b[(luma>>16)&255u];
                uint32_t p1=a[(luma>>8)&255u],p3=b[luma>>24];
                uint32_t ab=rounded_uv(p0,p1),cd=rounded_uv(p2,p3);
                *(full_word *)y=(p0&255u)|((p1&255u)<<8)|((p2&255u)<<16)|(p3<<24);
                *(full_word *)uv=((ab&65535u)|(cd<<16))^0x80808080u;
            } else {
                full_one_pair(y,uv,table);
                full_one_pair(y+2,uv+2,table);
            }
            y+=4;
            uv+=4;
            width-=4;
        }
    }
    for(unsigned x=0;x<width;x+=2) full_one_pair(y+x,uv+x,table);
}

static inline void full_row(unsigned char *y,unsigned char *uv,unsigned width,const uint32_t *table,
                            unsigned weight)
{
    uint32_t alias=pin_lookup();
    lookup_row(y,uv,width,table,alias,weight);
    unpin_lookup(alias);
}

/* Keep neighboring rows of the same subject together in the A7 data cache.
 * Planar tiles allow the slave mover to submit Y and UV independently. */
enum { STRIP_ROWS=8, TILE_WIDTH=128 };
static inline void full_strip_pinned(unsigned char *data,unsigned width,unsigned rows,const uint32_t *table,
                                     uint32_t pinned,unsigned weight,struct film_grain grain)
{
    for(unsigned first=0;first<rows;first+=STRIP_ROWS) {
        uint32_t alias=pinned ? pinned : pin_lookup();
        unsigned end=rows-first<STRIP_ROWS ? rows : first+STRIP_ROWS;
        for(unsigned x=0;x<width;x+=TILE_WIDTH) {
            unsigned n=width-x<TILE_WIDTH ? width-x : TILE_WIDTH;
            for(unsigned i=first;i<end;++i) {
                unsigned char *row=data+i*width+x;
                lookup_row(row,row+rows*width,n,table,alias,weight);
            }
        }
        if(!pinned) unpin_lookup(alias);
        if(grain.seed) {
            for(unsigned i=first;i<end;++i)
                film_grain_row(data+i*width,width,film_grain_offset(grain,i));
        }
    }
}

static inline void full_strip(unsigned char *data,unsigned width,unsigned rows,const uint32_t *table,
                              unsigned weight,struct film_grain grain)
{
    full_strip_pinned(data,width,rows,table,0,weight,grain);
}
#endif
