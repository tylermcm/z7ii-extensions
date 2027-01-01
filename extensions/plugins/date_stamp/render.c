/* SPDX-License-Identifier: MIT */
#include "stamp.h"
#include "../../sdk/abi/slave_peer.h"
#include "../../sdk/core/jpeg_backup.h"
#include "../photo_xpan/jpeg_crop.h"

typedef uint32_t u32;
typedef unsigned char byte;
#define WORD(a) (*(const volatile u32 *)(a))

#ifdef Z72_STAMP_SLAVE
enum { CONTEXT_START=0xc1000000u, CONTEXT_END=0xc8200000u,
       PLANE_START=0xc8000000u, PAGE_TABLE=0xc18e4000u,JPEG_MODE=0x10135ac1u };
#else
enum { CONTEXT_START=0xb1800000u, CONTEXT_END=0xb5f00000u,
       PLANE_START=0xb6000000u, PAGE_TABLE=0xb2b74000u,JPEG_MODE=0x103ad5c1u };
#endif

enum { COLS=8, ROWS=12, TEXT_MAX=28, BACKUP_BYTES=512*1024,
       PREVIEW_BACKUP_BYTES=128*1024,PREVIEWS=3 };
static u32 occupied,preview_busy;

/* One scanline workspace per encoder guard, private to this processor.
 * Previews share preview_busy and are drawn sequentially. Each transfer
 * rebuilds the state it needs from the current photo's plan.
 * At unit <= 14 the text is <= 3136 px,
 * above that the backup limit bounds its length to 512 KiB / (12 * 15).
 * The short axis is at most 12 * 33 px. Allow one glow sample on each end. */
enum { LINE_MAX=3200, PAD=34 };
struct stamp_span { uint16_t begin,end; };
struct stamp_scan {
    uint16_t edge[TEXT_MAX*COLS+1];
    byte vertex[(TEXT_MAX*COLS+1)*(ROWS+1)];
    struct stamp_span spans[TEXT_MAX*COLS];
    _Alignas(4) uint16_t core[LINE_MAX+2*PAD];
    uint16_t above[LINE_MAX],below[LINE_MAX];
};
static struct stamp_scan scans[2];

struct stamp_plan {
    u32 left,top,right,bottom,origin_x,origin_y,columns,step,unit,orientation;
    struct stamp_scan *scan;
    byte dots[TEXT_MAX][ROWS];
};

static u32 backup_plane_bytes(const struct stamp_plan *plan)
{
    return (plan->right-plan->left)*(plan->bottom-plan->top);
}

void z72_stamp_publish(struct stamp_channel *channel,const struct stamp_style *style,int remote)
{
    union { struct stamp_style style; u32 words[12]; } data={.words={0}};
    data.style=*style;
    u32 generation=__atomic_load_n(&channel->generation,__ATOMIC_RELAXED);
    __atomic_store_n(&channel->generation,generation+1,__ATOMIC_RELEASE);
    const byte *second_line=(const byte *)channel+32;
    if (remote) z72_slave_peer_clean(second_line,32);
    else __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (unsigned i=0;i<12;++i) __atomic_store_n(&channel->payload[i],data.words[i],__ATOMIC_RELAXED);
    if (remote) z72_slave_peer_clean(channel,32);
    __atomic_store_n(&channel->generation,generation+2,__ATOMIC_RELEASE);
    if (remote) z72_slave_peer_clean(second_line,32);
}

int z72_stamp_snapshot(const struct stamp_channel *channel,struct stamp_style *style,int remote)
{
    union { struct stamp_style style; u32 words[12]; } data;
    if (remote) z72_slave_peer_invalidate(channel,sizeof(*channel));
    u32 generation=__atomic_load_n(&channel->generation,__ATOMIC_ACQUIRE);
    if (!generation || (generation&1u)) return 0;
    for (unsigned i=0;i<12;++i) data.words[i]=__atomic_load_n(&channel->payload[i],__ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (remote) z72_slave_peer_invalidate(channel,sizeof(*channel));
    if (generation!=__atomic_load_n(&channel->generation,__ATOMIC_RELAXED) || !data.style.enabled) return 0;
    *style=data.style;
    return 1;
}

static int date_text(const byte *date,const struct stamp_style *style,char text[TEXT_MAX])
{
    static const byte days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    u32 year=date[0]|((u32)date[1]<<8),month=date[2],day=date[3];
    if (year<2000 || year>2099 || !month || month>12 || !day ||
        day>days[month-1]+(u32)(month==2 && !(year&3u)) ||
        date[4]>23 || date[5]>59 || date[6]>59) return 0;
    const u32 values[]={year,year%100,month,day,date[4],date[5],date[6]};
    unsigned n=0;
    for (unsigned i=0;i<STAMP_FORMAT_BYTES && style->format[i];++i) {
        unsigned field=(byte)style->format[i];
        unsigned count=field==STAMP_YEAR ? 4 : field<=STAMP_SECOND ? 2 : 1;
        if (n+count>TEXT_MAX) return 0;
        if (count==1) text[n]=(char)field;
        else {
            u32 value=values[field-1];
            for (unsigned j=count;j;--j) {
                text[n+j-1]=(char)('0'+value%10);
                value/=10;
            }
        }
        n+=count;
    }
    return (int)n;
}

static void glyph(byte rows[ROWS],char ch,u32 font)
{
    static const byte segments[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    static const byte mono[10][7]={
        {14,17,19,21,25,17,14},{4,6,4,4,4,4,14},{14,17,16,8,4,2,31},
        {15,16,16,14,16,16,15},{8,12,10,9,31,8,8},{31,1,1,15,16,16,15},
        {14,1,1,15,17,17,14},{31,16,8,4,2,2,2},{14,17,17,14,17,17,14},
        {14,17,17,30,16,16,14}
    };
    for (unsigned i=0;i<ROWS;++i) rows[i]=0;
    if (ch>='0' && ch<='9') {
        unsigned digit=ch-'0';
        if (font==STAMP_MONO) {
            for (unsigned i=0;i<7;++i) rows[i+2]=mono[digit][i]<<1;
        } else {
            unsigned on=segments[digit];
            if (on&1u) rows[1]=0x3c;
            if (on&0x40u) rows[5]=0x3c;
            if (on&8u) rows[9]=0x3c;
            for (unsigned i=2;i<=4;++i) rows[i]=(on&0x20u ? 0x06 : 0)|(on&2u ? 0x60 : 0);
            for (unsigned i=6;i<=8;++i) rows[i]=(on&0x10u ? 0x06 : 0)|(on&4u ? 0x60 : 0);
        }
    } else if (ch==':' || ch=='.') {
        rows[8]=0x18;
        if (ch==':') rows[4]=0x18;
    } else if (ch=='-') rows[5]=0x3c;
    else if (ch=='\'') rows[1]=rows[2]=0x30;
    else if (ch=='/') for (unsigned i=0;i<8;++i) rows[i+1]=1u<<(6u-i/2u);
}

static __attribute__((target("hwdiv"))) int plan_stamp(struct stamp_plan *p,
    const struct z72_xpan_nv16 *s,const struct stamp_style *style,const byte *date,u32 orientation,int preview)
{
    char text[TEXT_MAX];
    int count=date_text(date,style,text);
    if (!count || orientation>2 || !style->size || style->size>6 || style->margin>15 ||
        style->horizontal>100 || style->vertical>100) return 0;
    u32 w=orientation ? s->height : s->width;
    u32 h=orientation ? s->width : s->height;
    u32 span=w<h ? w : h;
    u32 margin=span*style->margin/100u;
    u32 unit=(span*style->size+500u)/1000u;
    if (preview && !unit) unit=1;
    u32 columns=(u32)count*COLS,dx=columns*unit,dy=ROWS*unit;
    /* Keep the two backups bounded even for a long format on XPAN or portrait. */
    while (unit && (dx+margin*2>w || dy+margin*2>h || (dx+2)*(dy+2)>BACKUP_BYTES)) {
        --unit;
        dx=columns*unit;
        dy=ROWS*unit;
    }
    if (!unit) return 0;
    u32 x=margin+((w-2*margin-dx)*style->horizontal+50u)/100u;
    u32 y=margin+((h-2*margin-dy)*style->vertical+50u)/100u;
    p->origin_x=x;
    p->origin_y=y;
    p->orientation=orientation;
    if (orientation==1) {
        p->left=s->width-y-dy; p->right=s->width-y;
        p->top=x; p->bottom=x+dx;
    } else if (orientation==2) {
        p->left=y; p->right=y+dy;
        p->top=s->height-x-dx; p->bottom=s->height-x;
    } else {
        p->left=x; p->right=x+dx;
        p->top=y; p->bottom=y+dy;
    }
    p->left&=~1u;
    p->right=(p->right+1u)&~1u;
    p->columns=columns;
    p->unit=unit;
    p->step=65536u/unit;
    p->scan=&scans[!!preview];
    if (p->right-p->left>LINE_MAX || unit>PAD) return 0;
    for (int i=0;i<count;++i) glyph(p->dots[i],text[i],style->font);
    return 1;
}

static inline unsigned dot(const struct stamp_plan *p,u32 x,u32 y)
{
    if (x>=p->columns || y>=ROWS) return 0;
    return (p->dots[x/COLS][y]>>(x%COLS))&1u;
}

/* Keep the exact fixed-point phase across glyphs. Truncating 65536/unit
 * can put the next cell a pixel past an integer multiple of unit. */
static void prepare_scan(const struct stamp_plan *p)
{
    u32 cells=p->orientation ? ROWS : p->columns;
    u32 length=cells*p->unit,cell=0;
    uint16_t *edge=p->scan->edge;
    edge[0]=0;
    for (u32 i=0,q=128;i<length;++i,q+=p->step)
        if ((q>>16)>cell) edge[++cell]=i;
    edge[cells]=length;

    /* At each vertex store the two adjacent dots on the fixed axis. The
     * four possible interpolation results only depend on the row phase. */
    u32 bands=p->orientation ? p->columns : ROWS;
    byte *v=p->scan->vertex;
    for (u32 r=0;r<bands;++r) {
        for (u32 k=0;k<cells;++k)
            *v++=p->orientation ? dot(p,r,k)+2*dot(p,r+1,k)
                                : dot(p,k,r)+2*dot(p,k,r+1);
        *v++=0;
    }
}

/* A cell with four blank corners cannot affect either plane. Derive the
 * same disjoint, pair-aligned spans on apply and undo. They depend only on
 * this photo's immutable plan, never on the condition of the image. */
static u32 band_spans(const struct stamp_plan *p,u32 band,u32 gap)
{
    struct stamp_scan *scan=p->scan;
    u32 cells=p->orientation ? ROWS : p->columns;
    const byte *v=scan->vertex+band*(cells+1);
    u32 n=0,k=0;
    while (k<cells) {
        if (!(v[k]|v[k+1])) { ++k; continue; }
        u32 first=scan->edge[k];
        do { ++k; } while (k<cells && (v[k]|v[k+1]));
        u32 end=scan->edge[k];
        if (p->orientation==1) {
            u32 length=scan->edge[cells],tmp=first;
            first=length-end;
            end=length-tmp;
        }
        scan->spans[n++]=(struct stamp_span){(gap+first)&~1u,(gap+end+1u)&~1u};
    }
    return n;
}

/* Interpolate the fixed axis once per grid vertex. The two axes can be
 * evaluated in either order since the only rounding is at the end. */
static void coverage(const struct stamp_plan *p,u32 fixed,uint16_t *out)
{
    const uint16_t *edge=p->scan->edge;
    u32 cells=p->orientation ? ROWS : p->columns;
    u32 gy=(fixed*p->step+128u)>>8,row=gy>>8,fy=gy&255u;
    u32 reverse=p->orientation==1,length=edge[cells];
    if (row>=(p->orientation ? p->columns : ROWS)) {
        for (u32 i=0;i<length;++i) out[i]=0;
        return;
    }
    const byte *v=p->scan->vertex+row*(cells+1);
    const u32 value[]={0,256u-fy,fy,256};
    u32 a=value[v[0]];
    for (u32 k=0;k<cells;++k) {
        u32 b=value[v[k+1]],first=edge[k],end=edge[k+1];
        if (a==b) {
            u32 start=reverse ? length-end : first;
            for (u32 i=0;i<end-first;++i) out[start+i]=a;
        } else {
            u32 q=first*p->step+128u;
            for (u32 i=first;i<end;++i,q+=p->step) {
                u32 fx=(q>>8)&255u;
                out[reverse ? length-1-i : i]=(a*(256u-fx)+b*fx)>>8;
            }
        }
        a=b;
    }
}

static unsigned blend(unsigned a,unsigned b,unsigned weight)
{
    return (a*(256u-weight)+b*weight+128u)>>8;
}

static void scan_row(const struct stamp_plan *p,u32 fixed,u32 gap,int glow)
{
    struct stamp_scan *scan=p->scan;
    u32 width=p->right-p->left,unit=p->unit;
    uint16_t *core=scan->core+PAD;
    core[0]=core[width-1]=0;
    coverage(p,fixed,core+gap);
    if (glow) {
        /* The last column and row of every glyph are blank. Beyond the
         * text both glow taps are zero, even at the rounded final cell. */
        for (u32 i=0;i<unit;++i) {
            scan->core[PAD-1-i]=0;
            core[width+i]=0;
        }
        coverage(p,fixed-unit,scan->above+gap);
        coverage(p,fixed+unit,scan->below+gap);
    }
}

/* Work from the CPU backup. Native NV16 planes may be uncached. A pair of
 * pixels shares its chroma, including at an odd left/right stamp boundary. */
static void paint(const struct stamp_plan *p,const struct stamp_style *style,
                  byte *y,byte *uv,const byte *saved_y,const byte *saved_uv,
                  struct stamp_span span,u32 gap)
{
    const struct stamp_scan *scan=p->scan;
    const uint16_t *core=scan->core+PAD;
    u32 unit=p->unit,length=(p->orientation ? ROWS : p->columns)*unit;
    for (u32 x=span.begin;x<span.end;x+=2) {
        unsigned a=core[x],b=core[x+1],weight;
        if (!style->glow) {
            if (!(a|b)) continue;
            if (style->opacity!=255) {
                a=a*style->opacity/255u;
                b=b*style->opacity/255u;
            }
            y[x]=(byte)blend(saved_y[x],style->y,a);
            y[x+1]=(byte)blend(saved_y[x+1],style->y,b);
            weight=(a+b)/2u;
        } else {
            unsigned both=0;
            for (u32 i=x;i<x+2;++i) {
                if (i-gap>=length) continue;
                unsigned ink=core[i]*style->opacity/255u;
                unsigned halo=core[i+unit]+(core-unit)[i]+scan->above[i]+scan->below[i];
                halo=halo*style->opacity/4096u;
                if (!(ink|halo)) continue;
                unsigned value=saved_y[i];
                if (value<235) value=blend(value,235,halo);
                y[i]=(byte)blend(value,style->y,ink);
                both+=ink+halo;
            }
            if (!both) continue;
            weight=both>512u ? 256u : both/2u;
        }
        uv[x]=(byte)blend(saved_uv[x],style->cb,weight);
        uv[x+1]=(byte)blend(saved_uv[x+1],style->cr,weight);
    }
}

static int plane(u32 address,u32 bytes)
{
    if ((address&63u) || address<PLANE_START || address>UINT32_MAX-bytes) return -1;
    int cached=0;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        u32 type=WORD(PAGE_TABLE+page*4u)^(page<<20);
        if (type!=0x14422u && type!=0x14426u) return -1;
        cached|=type==0x14426u;
    }
    return cached;
}

struct stamp_surface {
    struct z72_xpan_nv16 shape;
    u32 ybytes,uvbytes;
    int cy,cuv;
};

static int overlaps(u32 a,u32 bytes_a,u32 b,u32 bytes_b)
{
    return a<b+bytes_b && b<a+bytes_a;
}

static int surface(struct stamp_surface *out,const struct z72_xpan_nv16 *s)
{
    if (s->format!=1 || s->offset || s->extra || !s->width || s->width>8256 || (s->width&1u) ||
        !s->height || s->height>5504 || s->pitch_y<s->width || s->pitch_uv<s->width ||
        s->pitch_y>8320 || s->pitch_uv>8320) return 0;
    /* A cropped last row does not own the source pitch tail. */
    u32 ybytes=(s->height-1u)*s->pitch_y+s->width,uvbytes=(s->height-1u)*s->pitch_uv+s->width;
    int cy=plane(s->y,ybytes),cuv=plane(s->uv,uvbytes);
    if (cy<0 || cuv<0 || (cy && (s->pitch_y&31u)) || (cuv && (s->pitch_uv&31u)) ||
        overlaps(s->y,ybytes,s->uv,uvbytes)) return 0;
    out->shape=*s;
    out->ybytes=ybytes;
    out->uvbytes=uvbytes;
    out->cy=cy;
    out->cuv=cuv;
    return 1;
}

static int table_ready(void)
{
    u32 ttbr,ctl;
    __asm__ volatile("mrc p15,0,%0,c2,c0,0\n mrc p15,0,%1,c2,c0,2" : "=&r"(ttbr),"=&r"(ctl));
    return !(ctl&0x80000007u) && (ttbr&0xffffc000u)==PAGE_TABLE;
}

static void cache_row(byte *address,u32 bytes,int clean)
{
    u32 lead=(u32)address&31u;
    if (clean) z72_slave_peer_clean(address-lead,bytes+lead);
    else z72_slave_peer_invalidate(address-lead,bytes+lead);
}

static void copy(byte *to,const byte *from,u32 count)
{
    /* Do not widen an access past a crop edge or assume a native pitch is
     * even. Both the source and backup must meet the access alignment. */
    typedef uint32_t word __attribute__((may_alias));
    typedef uint16_t half __attribute__((may_alias));
    uintptr_t alignment=(uintptr_t)to|(uintptr_t)from;
    u32 i=0;
    if (!(alignment&3u)) {
        for (;i+16<=count;i+=16) {
            word *d=(void *)(to+i);
            const word *s=(const void *)(from+i);
            word a=s[0],b=s[1],c=s[2],d3=s[3];
            d[0]=a; d[1]=b; d[2]=c; d[3]=d3;
        }
    }
    if (!(alignment&1u)) {
        for (;i+8<=count;i+=8) {
            half *d=(void *)(to+i);
            const half *s=(const void *)(from+i);
            half a=s[0],b=s[1],c=s[2],d3=s[3];
            d[0]=a; d[1]=b; d[2]=c; d[3]=d3;
        }
        for (;i+2<=count;i+=2) *(half *)(to+i)=*(const half *)(from+i);
    }
    for (;i<count;++i) to[i]=from[i];
}

static void transfer(const struct stamp_surface *image,const struct stamp_plan *p,
                     const struct stamp_style *style,byte *saved_y,byte *saved_uv,int restore)
{
    const struct z72_xpan_nv16 *s=&image->shape;
    u32 width=p->right-p->left,offset=0;
    u32 start=p->orientation==1 ? s->width-p->origin_y-ROWS*p->unit :
              p->orientation==2 ? p->origin_y : p->origin_x;
    u32 gap=start-p->left,band=UINT32_MAX,count=1;
    /* Small previews have short runs. Glow extends beyond the ink, so it
     * also uses the entire width. Each preview rebuilds its own grid. */
    int sparse=!style->glow && p->unit>=4;
    if (!restore || sparse) prepare_scan(p);
    struct stamp_span *spans=p->scan->spans;
    spans[0]=(struct stamp_span){0,width};
    for (u32 row=p->top;row<p->bottom;++row,offset+=width) {
        u32 fixed=p->orientation==2 ? p->bottom-1-row : row-p->top;
        u32 grid=(fixed*p->step+128u)>>16;
        if (sparse && grid!=band) {
            band=grid;
            count=band_spans(p,band,gap);
        }
        if (!count) continue;
        if (!restore) scan_row(p,fixed,gap,style->glow);
        byte *y=(void *)(s->y+row*s->pitch_y+p->left),*uv=(void *)(s->uv+row*s->pitch_uv+p->left);
        if (image->cy) cache_row(y,width,0);
        if (image->cuv) cache_row(uv,width,0);
        for (u32 j=0;j<count;++j) {
            u32 x=spans[j].begin,bytes=spans[j].end-x;
            if (restore) {
                copy(y+x,saved_y+offset+x,bytes);
                copy(uv+x,saved_uv+offset+x,bytes);
            } else {
                copy(saved_y+offset+x,y+x,bytes);
                copy(saved_uv+offset+x,uv+x,bytes);
                paint(p,style,y,uv,saved_y+offset,saved_uv+offset,spans[j],gap);
            }
        }
        if (image->cy) cache_row(y,width,1);
        if (image->cuv) cache_row(uv,width,1);
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static u32 stamp_encode(u32 request,const struct stamp_jpeg *job,u32 *used,int preview)
{
    u32 (*encode)(u32)=(void *)job->encoder;
    if (!job->style.enabled || !z72_xpan_jpeg_ram(request,0x30,CONTEXT_START,CONTEXT_END) ||
        !z72_xpan_jpeg_ram(job->owner,0x4f8,CONTEXT_START,CONTEXT_END) ||
        (WORD(request+0xc)&255u) || WORD(request+0x28)) return encode(request);
    u32 source=WORD(request),meta=WORD(job->owner+0x4f4);
    if (!z72_xpan_jpeg_ram(source,sizeof(struct z72_xpan_nv16),CONTEXT_START,CONTEXT_END) ||
        !z72_xpan_jpeg_ram(meta,0x286b,CONTEXT_START,CONTEXT_END) || !table_ready()) return encode(request);
    struct stamp_surface image;
    if (!surface(&image,(const void *)source)) return encode(request);
    /* Like the whole previews: only photos with a JPEG show the date. */
    if (preview && !((int (*)(u32))JPEG_MODE)(meta+0x200)) return encode(request);
    struct stamp_plan p;
    const byte *data=(const void *)meta;
    if (!plan_stamp(&p,&image.shape,&job->style,data+0x2864,data[0x2855],preview) ||
        __atomic_exchange_n(used,1,__ATOMIC_ACQUIRE)) return encode(request);
    u32 bytes=backup_plane_bytes(&p);
    z72_jpeg_backup storage={0};
    byte *backup=z72_jpeg_backup_acquire(&storage,2u*bytes);
    if (!backup) {
        __atomic_store_n(used,0,__ATOMIC_RELEASE);
        return encode(request);
    }
    transfer(&image,&p,&job->style,backup,backup+bytes,0);
    u32 result=encode(request);
    transfer(&image,&p,&job->style,backup,backup+bytes,1);
    z72_jpeg_backup_release(&storage);
    __atomic_store_n(used,0,__ATOMIC_RELEASE);
    return result;
}

uint32_t z72_stamp_encode(u32 request,void *context)
{
    return stamp_encode(request,context,&occupied,0);
}

uint32_t z72_stamp_encode_preview(u32 request,void *context)
{
    return stamp_encode(request,context,&preview_busy,1);
}

static int intersects(const struct stamp_surface *a,const struct stamp_surface *b)
{
    return overlaps(a->shape.y,a->ybytes,b->shape.y,b->ybytes) ||
           overlaps(a->shape.y,a->ybytes,b->shape.uv,b->uvbytes) ||
           overlaps(a->shape.uv,a->uvbytes,b->shape.y,b->ybytes) ||
           overlaps(a->shape.uv,a->uvbytes,b->shape.uv,b->uvbytes);
}

struct preview_patch {
    struct stamp_surface image;
    struct stamp_plan plan;
    u32 offset;
};
static struct preview_patch patches[PREVIEWS];

uint32_t z72_stamp_encode_previews(u32 request,u32 (*native)(u32),const struct stamp_style *style)
{
    static const byte descriptor[]={0x14,0x30,0x4c};
    if (!z72_xpan_jpeg_ram(request,0x10,CONTEXT_START,CONTEXT_END)) return native(request);
    u32 owner=WORD(request+0xc);
    if (!z72_xpan_jpeg_ram(owner,0x4f8,CONTEXT_START,CONTEXT_END)) return native(request);
    u32 previews=WORD(owner+0x418),meta=WORD(owner+0x4f4);
    if (!z72_xpan_jpeg_ram(previews,0x68,CONTEXT_START,CONTEXT_END) ||
        !z72_xpan_jpeg_ram(meta,0x286b,CONTEXT_START,CONTEXT_END) ||
        !((int (*)(u32))JPEG_MODE)(meta+0x200) || !table_ready() ||
        __atomic_exchange_n(&preview_busy,1,__ATOMIC_ACQUIRE)) return native(request);

    /* The native action synchronously encodes all ready preview planes. One
     * plane can feed both file types, so apply it once and undo it on return. */
    const byte *data=(const void *)meta;
    u32 count=0,used=0;
    for (unsigned i=0;i<PREVIEWS;++i) {
        const struct z72_xpan_nv16 *s=(const void *)(previews+descriptor[i]);
        struct preview_patch *patch=&patches[count];
        if (WORD(previews+8u+4u*i)!=1 || s->width>1920u || s->height>1280u ||
            !surface(&patch->image,s) || !plan_stamp(&patch->plan,s,style,data+0x2864,data[0x2855],1)) continue;
        u32 previous=0;
        while (previous<count && !intersects(&patch->image,&patches[previous].image)) ++previous;
        u32 bytes=backup_plane_bytes(&patch->plan);
        if (previous<count || bytes>PREVIEW_BACKUP_BYTES-used) continue;
        patch->offset=used;
        used+=bytes;
        ++count;
    }
    z72_jpeg_backup storage={0};
    byte *backup=used ? z72_jpeg_backup_acquire(&storage,2u*used) : 0;
    if (!backup) {
        __atomic_store_n(&preview_busy,0,__ATOMIC_RELEASE);
        return native(request);
    }
    for (u32 i=0;i<count;++i) {
        const struct preview_patch *patch=&patches[i];
        transfer(&patch->image,&patch->plan,style,backup+patch->offset,
                 backup+used+patch->offset,0);
    }
    u32 result=native(request);
    for (u32 i=0;i<count;++i) {
        const struct preview_patch *patch=&patches[i];
        transfer(&patch->image,&patch->plan,style,backup+patch->offset,
                 backup+used+patch->offset,1);
    }
    z72_jpeg_backup_release(&storage);
    __atomic_store_n(&preview_busy,0,__ATOMIC_RELEASE);
    return result;
}
