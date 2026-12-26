/* SPDX-License-Identifier: MIT */
/* Playback shows the small JPEGs inside a photo, which the camera makes from the
 * whole picture. While it encodes them, enlarge the part that the teleconverter
 * keeps to their full size. The sizes in the file stay as they were. The planes
 * can serve more than one file, so put them back afterwards. */
#include "preview_crop.h"
#include "jpeg_crop.h"
#include "slave_peer.h"
#ifndef Z72_STAMP_SLAVE
#include "diagnostics.h"
#include "xpan.h"
#include "../live_lut/full_master.h"
#endif

typedef uint32_t u32;
typedef unsigned char byte;
typedef u32 __attribute__((may_alias)) word;
#define WORD(a) (*(const volatile u32 *)(a))
#define HALF(a) (*(const volatile unsigned short *)(a))
#define BYTE(a) (*(const volatile byte *)(a))

#ifdef Z72_STAMP_SLAVE
enum { CONTEXT_START=0xc1000000u, CONTEXT_END=0xc8200000u, PLANE_START=0xc8000000u, PAGE_TABLE=0xc18e4000u,
       SAVES_JPEG=0x10135ac1u, COPY=0x101675b8u, TICKS_PER_MS=48000,
       POOLS=0xc167b6b8u, POOL_ROOM=0x100361ecu, ALLOC=0x10069db9u, FREE=0x10069e07u };
#else
enum { CONTEXT_START=0xb1800000u, CONTEXT_END=0xb5f00000u, PLANE_START=0xb6000000u, PAGE_TABLE=0xb2b74000u,
       SAVES_JPEG=0x103ad5c1u, COPY=0x10360facu, TICKS_PER_MS=1,
       POOLS=0xb1f7cbacu, POOL_ROOM=0x10104788u, ALLOC=0x1034fe31u, FREE=0x1034fe7fu };
#endif

enum { PREVIEWS=3, MAX_WIDTH=1920, MAX_HEIGHT=1280,
       OWNER_BYTES=0x4f8, SETTINGS_BYTES=0x286b, PICTURE=0x408, PREVIEW_SET=0x418, SETTINGS=0x4f4,
       IMAGE_AREA=0x200, NO_RAW_TAG=0x222, SPARE=2u<<20 };

struct preview {
    struct z72_xpan_nv16 shape;
    int cached_y,cached_uv;
    u32 top,rows,offset; /* Picture without black bars, and its place in the copy. */
};
/* Where the crop starts and how far to move for each pixel, in 1/65536. */
struct axis { u32 first,step; };

static u32 busy;
static struct preview found[PREVIEWS];
static _Alignas(8) byte lines[2][MAX_WIDTH];

#ifdef Z72_STAMP_SLAVE
static u32 crop_area(void) { return z72_xpan_slave_crop_area(); }
static struct z72_preview_status *report(void) { return z72_xpan_slave_preview_status(); }
static u32 ticks(void)
{
    u32 low,high;
    __asm__ volatile("isb\n\tmrrc p15,0,%0,%1,c14" : "=&r"(low),"=&r"(high) :: "memory");
    return low;
}
#else
static struct z72_preview_status local;
static u32 crop_area(void) { return z72_xpan_capture_area(); }
static struct z72_preview_status *report(void) { return &local; }
static u32 ticks(void) { return ((u32 (*)(void))0x1062e59du)(); }
#endif

static int ram(u32 address,u32 bytes) { return z72_xpan_jpeg_ram(address,bytes,CONTEXT_START,CONTEXT_END); }
static void copy(void *to,const void *from,u32 bytes) { ((void (*)(void *,const void *,u32))COPY)(to,from,bytes); }

/* About 4 MB for one encode, only where the camera keeps enough for itself.
 * Pool 0 also holds this module, so try it last. */
static byte *allocate(u32 bytes)
{
    for (u32 pool=2;pool--;) {
        const u32 id=WORD(POOLS+20u*pool);
        u32 info[4];
        if ((int)id<=0 || ((int (*)(u32,u32 *))POOL_ROOM)(id,info) || info[1] ||
            info[3]<bytes || info[2]<bytes+SPARE) continue;
        byte *data=((byte *(*)(u32,u32))ALLOC)(bytes,pool);
        if (data) return data;
    }
    return 0;
}

static int page_table_known(void)
{
    u32 ttbr,ctl;
    __asm__ volatile("mrc p15,0,%0,c2,c0,0\n mrc p15,0,%1,c2,c0,2" : "=&r"(ttbr),"=&r"(ctl));
    return !(ctl&0x80000007u) && (ttbr&0xffffc000u)==PAGE_TABLE;
}

/* Whether the plane is cached, or -1 if it is not image memory. */
static int plane(u32 address,u32 bytes)
{
    if ((address&63u) || address<PLANE_START || address>UINT32_MAX-bytes) return -1;
    int cached=0;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        const u32 type=WORD(PAGE_TABLE+page*4u)^(page<<20);
        if (type!=0x14422u && type!=0x14426u) return -1;
        cached|=type==0x14426u;
    }
    return cached;
}

static int overlap(const struct z72_xpan_nv16 *a,const struct z72_xpan_nv16 *b)
{
    const u32 starts[2][2]={{a->y,a->uv},{b->y,b->uv}};
    const u32 bytes[2][2]={{a->pitch_y*a->height,a->pitch_uv*a->height},{b->pitch_y*b->height,b->pitch_uv*b->height}};
    for (u32 i=0;i<4u;++i)
        if (starts[0][i&1u]<starts[1][i>>1]+bytes[1][i>>1] && starts[1][i>>1]<starts[0][i&1u]+bytes[0][i&1u]) return 1;
    return 0;
}

static __attribute__((target("hwdiv"))) int check(struct preview *p,const struct z72_crop_source *source)
{
    const struct z72_xpan_nv16 *s=&p->shape;
    if (s->format!=1 || s->offset || s->extra || s->width<16 || s->width>MAX_WIDTH || (s->width&3u) ||
        s->height<16 || s->height>MAX_HEIGHT || s->pitch_y<s->width || s->pitch_uv<s->width ||
        s->pitch_y>MAX_WIDTH+128u || s->pitch_uv>MAX_WIDTH+128u || ((s->pitch_y|s->pitch_uv)&3u)) return 0;
    const u32 ybytes=s->pitch_y*s->height,uvbytes=s->pitch_uv*s->height;
    p->cached_y=plane(s->y,ybytes);
    p->cached_uv=plane(s->uv,uvbytes);
    if (p->cached_y<0 || p->cached_uv<0 || (p->cached_y && (s->pitch_y&31u)) || (p->cached_uv && (s->pitch_uv&31u)) ||
        (s->y<s->uv+uvbytes && s->uv<s->y+ybytes)) return 0;
    /* 160 x 120 has black bars above and below the picture. The larger ones
     * are filled, even if their shape differs a little from the photo. */
    p->top=0;
    p->rows=s->height;
    const u32 rows=(s->width*source->height/source->width)&~1u;
    if (rows+s->height/32u<s->height) {
        p->rows=rows;
        p->top=(s->height-rows)/2u;
    }
    return 1;
}

static __attribute__((target("hwdiv"))) struct axis axis(u32 skipped,u32 kept,u32 whole,u32 pixels)
{
    const u32 step=(kept<<16)/whole;
    return (struct axis){skipped*((pixels<<16)/whole)+step/2u-0x8000u,step};
}

static void cache_row(u32 address,u32 bytes,int clean)
{
    const u32 lead=address&31u;
    if (clean) z72_slave_peer_clean((const void *)(address-lead),bytes+lead);
    else z72_slave_peer_invalidate((const void *)(address-lead),bytes+lead);
}

static void copy_plane(u32 address,u32 pitch,int cached,byte *kept,u32 width,u32 height,int restore)
{
    for (u32 row=0;row<height;++row,address+=pitch,kept+=width) {
        if (cached && !restore) cache_row(address,width,0);
        if (restore) copy((void *)address,kept,width);
        else copy(kept,(const void *)address,width);
        if (cached && restore) cache_row(address,width,1);
    }
}

static inline byte between(u32 a,u32 b,u32 weight) { return (byte)((a*256u+(b-a)*weight+128u)>>8); }

/* A chroma row holds pairs, so its neighbour is two bytes on. */
static void widen(byte *out,const byte *in,u32 width,struct axis x,u32 pair)
{
    u32 at=x.first;
    if (pair==1) {
        for (byte *end=out+width;out!=end;++out,at+=x.step) {
            const byte *p=in+(at>>16);
            *out=between(p[0],p[1],(at>>8)&255u);
        }
        return;
    }
    for (byte *end=out+width;out!=end;out+=2,at+=x.step) {
        const byte *p=in+(at>>16)*2u;
        const u32 weight=(at>>8)&255u;
        out[0]=between(p[0],p[2],weight);
        out[1]=between(p[1],p[3],weight);
    }
}

/* Four pixels at a time: image memory is slow to reach byte by byte. */
static void mix(word *out,const word *a,const word *b,u32 width,u32 weight)
{
    enum { EVEN=0x00ff00ff, HALVES=0x00800080 };
    const u32 rest=256u-weight;
    for (u32 i=0;i<width/4u;++i) {
        const u32 even=((a[i]&EVEN)*rest+(b[i]&EVEN)*weight+HALVES)>>8;
        const u32 odd=((a[i]>>8)&EVEN)*rest+((b[i]>>8)&EVEN)*weight+HALVES;
        out[i]=(even&EVEN)|(odd&~(u32)EVEN);
    }
}

static void enlarge(u32 address,u32 pitch,int cached,const byte *kept,u32 width,u32 rows,
                    struct axis x,struct axis y,u32 pair)
{
    /* Most output rows need the same two rows again. */
    u32 held[2]={~0u,~0u},at=y.first;
    for (u32 row=0;row<rows;++row,at+=y.step,address+=pitch) {
        const u32 above=at>>16;
        for (u32 n=above;n<above+2u;++n) {
            if (held[n&1u]==n) continue;
            widen(lines[n&1u],kept+n*width,width,x,pair);
            held[n&1u]=n;
        }
        mix((word *)address,(const word *)lines[above&1u],(const word *)lines[(above+1u)&1u],width,(at>>8)&255u);
        if (cached) cache_row(address,width,1);
    }
}

static void crop(const struct preview *p,const byte *kept,const struct z72_crop_source *source,
                 const struct z72_aspect_crop *window)
{
    const struct z72_xpan_nv16 *s=&p->shape;
    const u32 width=s->width,picture=p->top*width;
    const struct axis y=axis(window->top,window->height,source->height,p->rows);
    enlarge(s->y+p->top*s->pitch_y,s->pitch_y,p->cached_y,kept+picture,width,p->rows,
            axis(window->left,window->width,source->width,width),y,1);
    enlarge(s->uv+p->top*s->pitch_uv,s->pitch_uv,p->cached_uv,kept+width*s->height+picture,width,p->rows,
            axis(window->left,window->width,source->width,width/2u),y,2);
}

/* Crop the previews only if the file itself gets the crop: a JPEG or RAW of
 * size Large. The main picture tells the size. Without it, trust the settings
 * of a photo that is saved as RAW only. */
static const struct z72_crop_source *photo_source(u32 owner,struct z72_preview_status *status)
{
    const u32 settings=WORD(owner+SETTINGS),picture=WORD(owner+PICTURE);
    if (!ram(settings,SETTINGS_BYTES)) return 0;
    const u32 jpeg=((u32 (*)(u32))SAVES_JPEG)(settings+IMAGE_AREA)!=0;
    status->settings=BYTE(settings+IMAGE_AREA)|((u32)BYTE(settings+NO_RAW_TAG)<<8)|(jpeg<<16);
    status->picture=0;
    if (ram(picture,0x34) && BYTE(picture+0x18)==1)
        status->picture=HALF(picture+0x22)|((u32)HALF(picture+0x24)<<16);
    const struct z72_crop_source *source=z72_crop_image_area(BYTE(settings+IMAGE_AREA));
    if (!source || BYTE(settings+NO_RAW_TAG)) return 0;
    if (!status->picture) return jpeg ? 0 : source;
    return status->picture==(source->width|((u32)source->height<<16)) ? source : 0;
}

static u32 find_previews(u32 owner,const struct z72_crop_source *source,struct z72_preview_status *status,u32 *bytes)
{
    static const byte descriptors[PREVIEWS]={0x14,0x30,0x4c};
    const u32 set=WORD(owner+PREVIEW_SET);
    u32 count=0;
    *bytes=0;
    for (u32 i=0;i<PREVIEWS;++i) status->sizes[i]=0;
    if (!ram(set,0x68)) return 0;
    for (u32 i=0;i<PREVIEWS;++i) {
        if (WORD(set+8u+4u*i)!=1) continue;
        struct preview *p=&found[count];
        p->shape=*(const struct z72_xpan_nv16 *)(set+descriptors[i]);
        status->sizes[i]=p->shape.width|((u32)p->shape.height<<16);
        if (!check(p,source)) continue;
        u32 other=0;
        while (other<count && !overlap(&p->shape,&found[other].shape)) ++other;
        if (other<count) continue;
        p->offset=*bytes;
        *bytes+=2u*p->shape.width*p->shape.height;
        ++count;
    }
    return count;
}

static void move_previews(u32 count,byte *kept,int restore)
{
    for (u32 i=0;i<count;++i) {
        const struct preview *p=&found[i];
        const struct z72_xpan_nv16 *s=&p->shape;
        byte *to=kept+p->offset;
        copy_plane(s->y,s->pitch_y,p->cached_y,to,s->width,s->height,restore);
        copy_plane(s->uv,s->pitch_uv,p->cached_uv,to+s->width*s->height,s->width,s->height,restore);
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static __attribute__((target("hwdiv"))) u32 encode_cropped(u32 request,u32 (*next)(u32),u32 area,
                                                           struct z72_preview_status *status)
{
    const u32 owner=ram(request,0x10) ? WORD(request+0xcu) : 0;
    status->result=PREVIEW_CONTEXT;
    if (!ram(owner,OWNER_BYTES) || !page_table_known()) return next(request);
    const struct z72_crop_source *source=photo_source(owner,status);
    struct z72_aspect_crop window;
    status->result=PREVIEW_SIZE;
    if (!source || !z72_aspect_crop(area,source->width,source->height,&window)) return next(request);
    u32 bytes;
    const u32 count=find_previews(owner,source,status,&bytes);
    status->result=PREVIEW_PLANES;
    if (!count) return next(request);
    byte *block=allocate(bytes+7u);
    status->result=PREVIEW_MEMORY;
    if (!block) return next(request);

    byte *kept=(byte *)(((u32)block+7u)&~7u);
    u32 start=ticks();
    move_previews(count,kept,0);
    for (u32 i=0;i<count;++i) crop(&found[i],kept+found[i].offset,source,&window);
    __asm__ volatile("dsb sy" ::: "memory");
    u32 spent=ticks()-start;
    const u32 result=next(request);
    start=ticks();
    move_previews(count,kept,1);
    spent+=ticks()-start;
    ((void (*)(void *))FREE)(block);
    status->ms=spent/TICKS_PER_MS;
    status->result=PREVIEW_CROPPED;
    ++status->cropped;
    return result;
}

uint32_t z72_xpan_encode_previews(uint32_t request,uint32_t (*next)(uint32_t))
{
    const u32 area=crop_area();
    /* The Viewfinder area crops have another shape than the previews. */
    if (area<Z72_VIEW_COUNT || area>=Z72_CROP_COUNT) return next(request);
    struct z72_preview_status *status=report();
    __atomic_fetch_add(&status->photos,1,__ATOMIC_RELAXED);
    if (__atomic_exchange_n(&busy,1,__ATOMIC_ACQUIRE)) {
        status->result=PREVIEW_BUSY;
        return next(request);
    }
    status->area=area;
    const u32 result=encode_cropped(request,next,area,status);
#ifdef Z72_STAMP_SLAVE
    z72_slave_peer_clean(status,sizeof(*status));
#endif
    __atomic_store_n(&busy,0,__ATOMIC_RELEASE);
    return result;
}

#ifndef Z72_STAMP_SLAVE
static void log_status(struct z72_diagnostic_log *log,const char *processor,const struct z72_preview_status *status)
{
    static const char names[][9]={"photos","cropped","result","area","settings","picture","size_0","size_1","size_2","ms"};
    _Static_assert(sizeof(*status)==4u*sizeof(names)/sizeof(*names),"One name for each value");
    char key[24];
    for (u32 i=0;i<sizeof(names)/sizeof(*names);++i) {
        char *end=key;
        for (const char *p=processor;*p;) *end++=*p++;
        for (const char *p=names[i];(*end++=*p++);) {}
        z72_diagnostics_u32(log,key,((const u32 *)status)[i]);
    }
}

static void collect(struct z72_diagnostic_log *log)
{
    struct z72_preview_status peer;
    log_status(log,"main_",&local);
    if (full_xpan_preview_status(&peer)) log_status(log,"companion_",&peer);
}

const struct z72_diagnostics_source z72_xpan_diagnostics={"preview_crop",collect};
#endif
