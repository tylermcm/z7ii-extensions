/* SPDX-License-Identifier: MIT */
#include "proxy.h"
#include "adopt.h"
#include "link.h"
#include "import.h"
#include "pixel_merge.h"
#include "card_read.h"
#include "card_slots.h"
#include "dcf_jpeg.h"
#include "nef_file.h"
#include "photo_capture_hooks.h"
#include "photo_capture_state.h"
#include "slave_peer.h"
#include "work_buffer.h"
#ifdef Z72_PIXEL_MERGE_PEER
#include "diagnostics.h"
#endif

typedef z72_u32 u32;

enum {
    PROXY_WIDTH=1620, PROXY_HEIGHT=1080, PROXY_SMALL_WIDTH=1080, PROXY_SMALL_HEIGHT=720,
    /* Encoded bytes of the main image and of the 1620x1080 preview. */
    PROXY_LIMIT=2u<<20, PROXY_SMALL_LIMIT=1u<<20,
    PROXY_ROW_MAX=2*NX_IMAGE_WIDTH*6, PROXY_ROW_SLACK=64,
    PROXY_DC_WIDTH=NX_IMAGE_WIDTH/8, PROXY_DC_HEIGHT=NX_IMAGE_HEIGHT/8,
    PROXY_CHUNK=65536, PROXY_FAST_BITS=9,
    /* The full-size copy: encoded bytes, bytes of one source read, and the previews. */
    PROXY_FULL_LIMIT=20u<<20, PROXY_FULL_SMALL_LIMIT=12u<<20, PROXY_QUARTER_LIMIT=7u<<20,
    PROXY_PREVIEW_LIMIT=3u<<19,
    PROXY_FULL_ROWS=8, PROXY_JPEG_ROWS=16
};
static u32 proxy_stage,proxy_ms,proxy_width;
static struct dcf_jpeg_state proxy_state;
static unsigned char *proxy_transfer;
static int (*proxy_stop)(void);

static void proxy_result(u32 stage)
{
    __atomic_store_n(&proxy_stage,stage,__ATOMIC_RELAXED);
}

/* No integer divide instruction on the Cortex-A9. The quotient is below 1<<17. */
static unsigned proxy_ratio(unsigned numerator,unsigned denominator)
{
    unsigned quotient=0;
    for (unsigned bit=1u<<16;bit;bit>>=1) {
        unsigned trial=quotient|bit;
        if (trial*denominator<=numerator) quotient=trial;
    }
    return quotient;
}

static int proxy_stopped(void) { return z72_photo_powering_off() || proxy_stop(); }

/* ---- uncompressed outputs: one source row per proxy row, averaged across the columns ---- */

struct proxy_rows {
    unsigned short line[PROXY_WIDTH*3];
    unsigned short edge[PROXY_WIDTH+1];
    _Alignas(64) unsigned char data[PROXY_ROW_MAX+PROXY_ROW_SLACK];
};

static inline unsigned proxy_packed(const unsigned char *row,unsigned index)
{
    const unsigned bit=14u*index;
    const unsigned char *p=row+(bit>>3);
    return ((p[0]|(unsigned)p[1]<<8|(unsigned)p[2]<<16)>>(bit&7u))&0x3fffu;
}

/* Average the source columns of each proxy column and convert to sRGB bytes. */
static void proxy_row(struct proxy_rows *rows,const struct merge_picture *picture,
                      const unsigned char *data,unsigned width,unsigned char *out)
{
    const unsigned format=picture->format;
    const unsigned base=rows->edge[1];
    /* Cells are `base` or base+1 columns wide. */
    const unsigned whole=proxy_ratio(65536u,base),more=proxy_ratio(65536u,base+1);
    for (unsigned x=0;x<width;++x) {
        unsigned first=rows->edge[x],end=rows->edge[x+1],sum[3]={0,0,0};
        for (unsigned at=first;at<end;++at) {
            if (format==MERGE_NEFX) {
                for (unsigned c=0;c<3;++c) sum[c]+=proxy_packed(data,3*at+c);
            } else {
                const unsigned char *p=data+6*at;
                for (unsigned c=0;c<3;++c) sum[c]+=nx_u16(p+2*c);
            }
        }
        const unsigned scale=end-first>base ? more : whole;
        unsigned value[3];
        for (unsigned c=0;c<3;++c) value[c]=(sum[c]*scale)>>16;
        unsigned short *line=rows->line+3*x;
        if (format==MERGE_TIFF) {
            for (unsigned c=0;c<3;++c) line[c]=(unsigned short)value[c];
        } else {
            /* 14 bits per channel with the green doubled. The DNG samples have 16 bits. */
            const unsigned shift=format==MERGE_NEFX ? 0u : 2u;
            line[0]=(unsigned short)(value[0]>>shift);
            line[1]=(unsigned short)((value[1]>>shift)<<1);
            line[2]=(unsigned short)(value[2]>>shift);
        }
    }
    if (format!=MERGE_TIFF) merge_picture_render(picture,rows->line,width);
    for (unsigned i=0;i<3*width;++i) out[i]=(unsigned char)(rows->line[i]>>8);
}

static void proxy_edges(struct proxy_rows *rows,const struct merge_picture *picture,
                        unsigned width)
{
    for (unsigned x=0,at=0,rest=0;x<=width;++x) {
        rows->edge[x]=(unsigned short)at;
        for (rest+=picture->width;rest>=width;rest-=width) ++at;
    }
}

static unsigned proxy_stride(const struct merge_picture *picture)
{
    return picture->format==MERGE_NEFX ? (picture->width*21u)>>2 : picture->width*6u;
}

static u32 proxy_sample(const struct merge_picture *picture,unsigned char *image,
                        unsigned width,unsigned height)
{
    const unsigned stride=proxy_stride(picture);
    if (stride>PROXY_ROW_MAX || picture->width<width || picture->height<height) return PROXY_FORMAT;
    struct z72_buffer storage={0};
    if (!z72_buffer_acquire(&storage,sizeof(struct proxy_rows),Z72_LOCAL_ONLY)) return PROXY_MEMORY;
    struct proxy_rows *rows=(void *)storage.data;
    proxy_edges(rows,picture,width);
    u32 file[10],status=PROXY_READ;
    if (card_open(file,picture->path)) {
        status=0;
        /* The centre of each proxy row: (2y+1)*height/(2*rows), without dividing. */
        unsigned source=0,rest=picture->height;
        const unsigned step=2*height;
        for (unsigned y=0;y<height && !status;++y,rest+=2*picture->height) {
            while (rest>=step) { rest-=step; ++source; }
            if (!(y&31u) && proxy_stopped()) status=PROXY_CANCELLED;
            else if (file[7] || !nx_read(file,picture->data+source*stride,rows->data,stride))
                status=PROXY_READ;
            else proxy_row(rows,picture,rows->data,width,image+3*width*y);
        }
        if (!card_close(file) && !status) status=PROXY_READ;
    }
    z72_buffer_release(&storage);
    return status;
}

/* ---- JPEG output: the DC terms of the module's own baseline 4:2:0 stream ---- */

struct proxy_huffman {
    unsigned short fast[1u<<PROXY_FAST_BITS];    /* length<<8 | symbol, 0: longer code */
    unsigned maximum[17];                        /* first code above each length */
    int index[17];                               /* symbol index minus code, per length */
    unsigned char symbols[256];
};

struct proxy_jpeg {
    _Alignas(64) unsigned char chunk[PROXY_CHUNK];
    unsigned char image[PROXY_DC_WIDTH*PROXY_DC_HEIGHT*3];
    struct proxy_huffman table[2][2];            /* [class][id] */
    u32 *file;
    unsigned left,at,count,bits,available,failed,ended;
    unsigned short quant[4][64];                 /* in scan order */
    unsigned char zigzag[64];
    unsigned used;                               /* tables read, one bit each */
};

static unsigned proxy_byte(struct proxy_jpeg *jpeg)
{
    if (jpeg->at==jpeg->count) {
        unsigned bytes=jpeg->left<PROXY_CHUNK ? jpeg->left : PROXY_CHUNK;
        if (!bytes || !nx_read_current(jpeg->file,jpeg->chunk,bytes)) {
            jpeg->failed=1;
            return 0;
        }
        jpeg->left-=bytes;
        jpeg->count=bytes;
        jpeg->at=0;
    }
    return jpeg->chunk[jpeg->at++];
}

/* At least 16 bits in the buffer. Past a marker the stream reads as ones. */
static inline void proxy_fill(struct proxy_jpeg *jpeg)
{
    while (jpeg->available<=24) {
        unsigned byte=0xff;
        if (!jpeg->ended) {
            byte=proxy_byte(jpeg);
            if (byte==0xff && proxy_byte(jpeg)) jpeg->ended=1;
        }
        jpeg->bits|=byte<<(24-jpeg->available);
        jpeg->available+=8;
    }
}

static inline void proxy_drop(struct proxy_jpeg *jpeg,unsigned length)
{
    jpeg->bits<<=length;
    jpeg->available-=length;
}

static unsigned proxy_symbol(struct proxy_jpeg *jpeg,const struct proxy_huffman *table)
{
    proxy_fill(jpeg);
    unsigned entry=table->fast[jpeg->bits>>(32-PROXY_FAST_BITS)];
    if (entry) {
        proxy_drop(jpeg,entry>>8);
        return entry&255u;
    }
    for (unsigned length=PROXY_FAST_BITS+1;length<=16;++length) {
        unsigned code=jpeg->bits>>(32-length);
        if (code<table->maximum[length]) {
            proxy_drop(jpeg,length);
            return table->symbols[(unsigned)(table->index[length]+(int)code)&255u];
        }
    }
    jpeg->failed=1;
    return 0;
}

static int proxy_table(struct proxy_huffman *table,const unsigned char *counts,
                       const unsigned char *symbols,unsigned total)
{
    for (unsigned i=0;i<(1u<<PROXY_FAST_BITS);++i) table->fast[i]=0;
    for (unsigned i=0;i<total;++i) table->symbols[i]=symbols[i];
    unsigned code=0,index=0;
    for (unsigned length=1;length<=16;++length,code<<=1) {
        table->index[length]=(int)index-(int)code;
        for (unsigned i=0;i<counts[length-1];++i,++code,++index) {
            if (index>=total || code>=(1u<<length)) return 0;
            if (length<=PROXY_FAST_BITS) {
                unsigned first=code<<(PROXY_FAST_BITS-length),span=1u<<(PROXY_FAST_BITS-length);
                for (unsigned k=0;k<span;++k)
                    table->fast[first+k]=(unsigned short)(length<<8|symbols[index]);
            }
        }
        table->maximum[length]=code;
    }
    return index==total;
}

/* One 8x8 block: returns the DC difference. With `out`, the coefficients of the first
 * `size` rows and columns are stored there, dequantized; else they are skipped. */
static int proxy_block(struct proxy_jpeg *jpeg,unsigned id,short *out,unsigned size8)
{
    unsigned length=proxy_symbol(jpeg,&jpeg->table[0][id]);
    int difference=0;
    if (length>11) jpeg->failed=1;
    else if (length) {
        proxy_fill(jpeg);
        unsigned value=jpeg->bits>>(32-length);
        proxy_drop(jpeg,length);
        difference=value<(1u<<(length-1)) ? (int)value-(int)(1u<<length)+1 : (int)value;
    }
    for (unsigned k=1;k<64 && !jpeg->failed;++k) {
        unsigned symbol=proxy_symbol(jpeg,&jpeg->table[1][id]);
        unsigned size=symbol&15u;
        if (size) {
            k+=symbol>>4;
            proxy_fill(jpeg);
            if (out) {
                if (k>63 || size>10) { jpeg->failed=1; break; }
                const unsigned at=jpeg->zigzag[k],row=at>>3,column=at&7u;
                if (row<size8 && column<size8) {
                    const unsigned value=jpeg->bits>>(32-size);
                    int level=value<(1u<<(size-1)) ? (int)value-(int)(1u<<size)+1 : (int)value;
                    level*=(int)jpeg->quant[id][k];
                    out[row*size8+column]=(short)(level<-8192 ? -8192 : level>8191 ? 8191 : level);
                }
            }
            proxy_drop(jpeg,size);
        } else if (symbol==0xf0) k+=15;
        else break;
    }
    return difference;
}

static inline unsigned char proxy_clamp(int value)
{
    return (unsigned char)(value<0 ? 0 : value>255 ? 255 : value);
}

static int proxy_marker_header(struct proxy_jpeg *jpeg,const struct merge_picture *picture)
{
    unsigned char segment[256];
    unsigned frame=0;
    if (proxy_byte(jpeg)!=0xff || proxy_byte(jpeg)!=0xd8) return 0;
    for (;;) {
        if (proxy_byte(jpeg)!=0xff) return 0;
        unsigned marker=proxy_byte(jpeg),bytes=proxy_byte(jpeg)<<8;
        bytes|=proxy_byte(jpeg);
        if (jpeg->failed || bytes<2) return 0;
        bytes-=2;
        if (marker==0xe1) {
            while (bytes-- && !jpeg->failed) (void)proxy_byte(jpeg);
            continue;
        }
        if (bytes>sizeof(segment)) return 0;
        for (unsigned i=0;i<bytes;++i) segment[i]=(unsigned char)proxy_byte(jpeg);
        if (jpeg->failed) return 0;
        if (marker==0xdb) {
            if (bytes!=65 || segment[0]>3) return 0;
            for (unsigned i=0;i<64;++i) {
                if (!segment[1+i]) return 0;
                jpeg->quant[segment[0]][i]=segment[1+i];
            }
            jpeg->used|=1u<<segment[0];
        } else if (marker==0xc4) {
            unsigned total=0;
            if (bytes<17 || (segment[0]&0xee)) return 0;
            for (unsigned i=1;i<=16;++i) total+=segment[i];
            if (total!=bytes-17 ||
                !proxy_table(&jpeg->table[segment[0]>>4][segment[0]&1],segment+1,segment+17,total)) return 0;
        } else if (marker==0xc0) {
            static const unsigned char layout[]={3,1,0x22,0,2,0x11,1,3,0x11,1};
            if (bytes!=15 || segment[0]!=8 || !nx_equal(segment+5,layout,sizeof(layout)) ||
                (((unsigned)segment[3]<<8)|segment[4])!=picture->width ||
                (((unsigned)segment[1]<<8)|segment[2])!=picture->height) return 0;
            frame=1;
        } else if (marker==0xda) {
            static const unsigned char scan[]={3,1,0,2,0x11,3,0x11,0,63,0};
            return frame && bytes==sizeof(scan) && nx_equal(segment,scan,sizeof(scan)) &&
                (jpeg->used&3u)==3u;
        } else return 0;
    }
}

/* One pixel per 8x8 luma block at x1 and per 16x16 MCU at x2: PROXY_DC_WIDTH either way.
 * dc: the quantized DC values of the MCU. */
static void proxy_dc_mcu(struct proxy_jpeg *jpeg,unsigned scale,unsigned mx,unsigned my,
                         const int dc[6])
{
    int luma[4],chroma[2],sum=0;
    for (unsigned i=0;i<4;++i) {
        luma[i]=((dc[i]*(int)jpeg->quant[0][0]+4)>>3)+128;
        sum+=luma[i];
    }
    for (unsigned c=0;c<2;++c) chroma[c]=(dc[4+c]*(int)jpeg->quant[1][0]+4)>>3;
    const int r=(359*chroma[1])>>8,g=-((88*chroma[0]+183*chroma[1])>>8),b=(454*chroma[0])>>8;
    const unsigned pixels=scale==1 ? 4u : 1u;
    if (scale==2) luma[0]=(sum+2)>>2;
    for (unsigned i=0;i<pixels;++i) {
        const unsigned x=scale==1 ? 2*mx+(i&1) : mx,y=scale==1 ? 2*my+(i>>1) : my;
        unsigned char *out=jpeg->image+3*(y*PROXY_DC_WIDTH+x);
        out[0]=proxy_clamp(luma[i]+r);
        out[1]=proxy_clamp(luma[i]+g);
        out[2]=proxy_clamp(luma[i]+b);
    }
}

static u32 proxy_decode_scan(struct proxy_jpeg *jpeg,const struct merge_picture *picture)
{
    const unsigned scale=picture->width==NX_IMAGE_WIDTH ? 1u : 2u;
    const unsigned columns=picture->width>>4,lines=picture->height>>4;
    int dc[3]={0,0,0};
    for (unsigned my=0;my<lines;++my) {
        if (!(my&7u) && proxy_stopped()) return PROXY_CANCELLED;
        for (unsigned mx=0;mx<columns;++mx) {
            int values[6];
            for (unsigned i=0;i<6;++i) {
                const unsigned c=i<4 ? 0u : i-3;
                dc[c]+=proxy_block(jpeg,c!=0,0,0);
                values[i]=dc[c];
            }
            if (jpeg->failed) return PROXY_READ;
            proxy_dc_mcu(jpeg,scale,mx,my,values);
        }
    }
    return 0;
}

static void proxy_bilinear(const unsigned char *source,unsigned char *image,unsigned width,unsigned height)
{
    /* Source positions in 1/256 of a pixel. */
    const unsigned step_x=proxy_ratio((PROXY_DC_WIDTH-1)<<14,width-1);
    const unsigned step_y=proxy_ratio((PROXY_DC_HEIGHT-1)<<14,height-1);
    for (unsigned y=0;y<height;++y) {
        const unsigned v=(y*step_y)>>6,fy=v&255u;
        const unsigned char *top=source+3*PROXY_DC_WIDTH*(v>>8);
        const unsigned char *bottom=top+((v>>8)+1<PROXY_DC_HEIGHT ? 3*PROXY_DC_WIDTH : 0);
        for (unsigned x=0;x<width;++x) {
            const unsigned h=(x*step_x)>>6,fx=h&255u,left=3*(h>>8);
            const unsigned right=left+((h>>8)+1<PROXY_DC_WIDTH ? 3u : 0u);
            for (unsigned c=0;c<3;++c) {
                unsigned a=top[left+c]*(256-fx)+top[right+c]*fx;
                unsigned b=bottom[left+c]*(256-fx)+bottom[right+c]*fx;
                *image++=(unsigned char)((a*(256-fy)+b*fy+32768)>>16);
            }
        }
    }
}

/* Open the merged JPEG and read up to its scan. */
static u32 proxy_jpeg_open(struct proxy_jpeg *jpeg,u32 *file,const struct merge_picture *picture)
{
    jpeg->file=file;
    jpeg->left=file[7] ? 0 : file[6];
    jpeg->at=jpeg->count=jpeg->bits=jpeg->available=jpeg->failed=jpeg->ended=jpeg->used=0;
    for (unsigned k=0,x=0,y=0;k<64;++k) {
        jpeg->zigzag[k]=(unsigned char)(8*y+x);
        if ((x+y)&1u) {
            if (y==7) ++x;
            else if (!x) ++y;
            else { --x; ++y; }
        } else {
            if (x==7) ++y;
            else if (!y) ++x;
            else { ++x; --y; }
        }
    }
    if (proxy_marker_header(jpeg,picture)) return 0;
    return jpeg->failed ? PROXY_READ : PROXY_FORMAT;
}

static u32 proxy_decode(const struct merge_picture *picture,unsigned char *image,
                        unsigned width,unsigned height)
{
    if ((picture->width!=NX_IMAGE_WIDTH && picture->width!=2*NX_IMAGE_WIDTH) ||
        picture->height!=(picture->width==NX_IMAGE_WIDTH ? NX_IMAGE_HEIGHT : 2*NX_IMAGE_HEIGHT))
        return PROXY_FORMAT;
    struct z72_buffer storage={0};
    if (!z72_buffer_acquire(&storage,sizeof(struct proxy_jpeg),Z72_LOCAL_ONLY)) return PROXY_MEMORY;
    struct proxy_jpeg *jpeg=(void *)storage.data;
    u32 file[10],status=PROXY_READ;
    if (card_open(file,picture->path)) {
        status=proxy_jpeg_open(jpeg,file,picture);
        if (!status) status=proxy_decode_scan(jpeg,picture);
        if (!card_close(file) && !status) status=PROXY_READ;
    }
    if (!status) proxy_bilinear(jpeg->image,image,width,height);
    z72_buffer_release(&storage);
    return status;
}

/* The merge has no Picture Control and looks darker than the camera's own JPEG. This curve,
 * for the copy only, is the median from two series shot with Picture Control Neutral. The copy
 * of a merged JPEG looks like that JPEG: it lends its previews to it (adopt.c). */
static void proxy_curve(const struct merge_picture *picture,unsigned char curve[256])
{
    static const unsigned char knots[17]={0,17,37,59,84,111,136,156,173,191,208,224,236,243,248,252,255};
    for (unsigned i=0;i<256;++i) {
        const unsigned at=i>>4,part=i&15u;
        curve[i]=picture->format==MERGE_JPEG ? (unsigned char)i : (unsigned char)((knots[at]*(16-part)+knots[at+1]*part+8)>>4);
    }
}

static void proxy_tone(const struct merge_picture *picture,unsigned char *image,unsigned bytes)
{
    unsigned char curve[256];
    proxy_curve(picture,curve);
    for (unsigned i=0;i<bytes;++i) image[i]=curve[image[i]];
}

/* ---- the word on the picture ---- */

/* A small white MERGED on a black box in the upper left corner, below the line of icons that
 * playback draws there. Upright for orientations 1, 3, 6 and 8. Drawn at the size of each
 * embedded image, so that it can also be read in the 160x120 thumbnail. In the large main
 * image the box is about an eighth of the width. */
static void proxy_mark(const struct dcf_jpeg *job,unsigned char *rows,u32 stride,u32 first,
                       u32 width,u32 height)
{
    static const unsigned char glyphs[6][7]={
        {0x11,0x1b,0x15,0x15,0x11,0x11,0x11},       /* M */
        {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},       /* E */
        {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},       /* R */
        {0x0e,0x11,0x10,0x17,0x11,0x11,0x0f},       /* G */
        {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},       /* E */
        {0x1e,0x11,0x11,0x11,0x11,0x11,0x1e}        /* D */
    };
    /* Pixels per font cell. The box is 39 by 11 cells. */
    const u32 unit=width>=NX_IMAGE_WIDTH ? 26u : width>=NX_IMAGE_WIDTH/2 ? 13u :
        width>=PROXY_WIDTH ? 5u : width>=PROXY_SMALL_WIDTH ? 3u : width>=640 ? 2u : 1u;
    const u32 orientation=((const struct merge_picture *)job->arg)->orientation;
    const int sideways=orientation==6 || orientation==8;
    const u32 left=8*unit,top=(sideways ? width : height)>>3;
    /* The stored columns and rows that the box can cover. */
    const u32 across=sideways ? 11*unit : 39*unit,down=sideways ? 39*unit : 11*unit;
    const u32 from_x=orientation==3 ? width-left-across : orientation==6 ? top :
        orientation==8 ? width-top-across : left;
    const u32 from_y=orientation==3 ? height-top-down : orientation==6 ? height-left-down :
        orientation==8 ? left : top;
    for (u32 row=0;row<8 && first+row<height;++row) for (u32 sx=from_x;sx<from_x+across;++sx) {
        const u32 sy=first+row;
        if (sy<from_y || sy>=from_y+down) break;
        u32 x=sx,y=sy;                          /* upright position of the stored pixel */
        if (orientation==3) { x=width-1-sx; y=height-1-sy; }
        else if (orientation==6) { x=height-1-sy; y=sx; }
        else if (orientation==8) { x=sy; y=width-1-sx; }
        if (x<left || x>=left+39*unit || y<top || y>=top+11*unit) continue;
        u32 column=0,line=0,letter=0;
        for (x-=left;x>=unit;x-=unit) ++column;
        for (y-=top;y>=unit;y-=unit) ++line;
        unsigned char value=0;
        if (line>=2 && line<9 && column>=2 && column<37) {
            for (column-=2;column>=6;column-=6) ++letter;
            if (column<5 && (glyphs[letter][line-2]&(16u>>column))) value=255;
        }
        unsigned char *pixel=rows+row*stride+3*sx;
        pixel[0]=pixel[1]=pixel[2]=value;
    }
}

/* ---- saving and linking ---- */

static int proxy_allowed(const struct dcf_jpeg *job,int opening)
{
    return !proxy_stopped() && (!opening || z72_ready_drive((u32)(job->drive-'A'))==job->drive);
}

static const void *proxy_copy(const void *data,u32 bytes)
{
    Z72_CARD_CALL(0x10360facu,void,void *,const void *,u32)(proxy_transfer,data,bytes);
    z72_slave_peer_clean(proxy_transfer,bytes);
    return proxy_transfer;
}

static void proxy_exif(const struct dcf_jpeg *job,unsigned char *header,u32 width,u32 height,
                       const unsigned char stamp[12],u32 thumbnail_bytes)
{
    merge_picture_exif(job->arg,header,width,height,stamp,thumbnail_bytes);
    merge_jpeg_quality(header,((const struct merge_picture *)job->arg)->metadata);
}

int merge_proxy_thumbnail(const struct merge_picture *picture,unsigned char *rgb,int (*stop_requested)(void))
{
    enum { WIDTH=MERGE_THUMB_WIDTH, HEIGHT=MERGE_THUMB_HEIGHT, ROWS=107, TOP=(HEIGHT-ROWS)/2 };
    proxy_stop=stop_requested;
    for (u32 i=0;i<3*WIDTH*HEIGHT;++i) rgb[i]=0;
    unsigned char *image=rgb+3*WIDTH*TOP;
    if (proxy_sample(picture,image,WIDTH,ROWS)) return 0;
    proxy_tone(picture,image,3*WIDTH*ROWS);
    const struct dcf_jpeg job={.arg=picture};
    for (u32 y=0;y<HEIGHT;y+=8) proxy_mark(&job,rgb+3*WIDTH*y,3*WIDTH,y,WIDTH,HEIGHT);
    return 1;
}

/* ---- the full-size main image ----
 *
 * The merged file is read once, a few rows at a time, while the main image is encoded. At x2
 * each pixel is the average of 2x2, and a merged JPEG is decoded with a 4x4 inverse DCT.
 * The same rows make the pixels of the previews. */

struct proxy_lane {
    union {
        unsigned short line[NX_IMAGE_WIDTH*3];
        struct { unsigned char luma[16*16],chroma[2][8*8]; } mcu;
    } u;
};

struct proxy_full {
    const struct merge_picture *picture;
    unsigned char *preview,*source;              /* 1620x1080 RGB; rows or coefficients */
    u32 width,height,factor,stride,top,status;
    u32 next,at,rest;                            /* preview row, its source row */
    u32 file[10];
    int dc[3];
    unsigned char curve[256];
    struct proxy_rows *rows;
    struct proxy_jpeg *jpeg;
    struct proxy_lane lane[2];
};
static void (*proxy_progress)(unsigned percent);
static void (*proxy_parallel)(void (*run)(void *,unsigned),void *arg);
static struct proxy_full *proxy_making;

/* JPEG sources: each MCU holds the coefficients that the reduced blocks need. */
static inline u32 proxy_luma_size(u32 factor) { return factor==1 ? 8u : factor==2 ? 4u : 2u; }
static inline u32 proxy_chroma_size(u32 factor) { return factor==4 ? 4u : 8u; }
static inline u32 proxy_mcu_values(u32 factor)
{
    const u32 n=proxy_luma_size(factor),m=proxy_chroma_size(factor);
    return 4*n*n+2*m*m;
}
static inline u32 proxy_mcu_shift(u32 factor) { return factor==1 ? 4u : factor==2 ? 3u : 2u; }

static int proxy_load_jpeg(struct proxy_full *full,u32 y,u32 rows)
{
    struct proxy_jpeg *jpeg=full->jpeg;
    const u32 factor=full->factor,shift=proxy_mcu_shift(factor);
    const u32 n=proxy_luma_size(factor),m=proxy_chroma_size(factor),values=proxy_mcu_values(factor);
    const u32 columns=full->picture->width>>4,scale=full->picture->width==NX_IMAGE_WIDTH ? 1u : 2u;
    short *out=(short *)full->source;
    for (u32 my=y>>shift;my<(y+rows)>>shift;++my) {
        if (proxy_stopped()) return 0;
        for (u32 mx=0;mx<columns;++mx,out+=values) {
            for (u32 i=0;i<values;++i) out[i]=0;
            int dc[6];
            for (u32 i=0;i<6;++i) {
                const u32 c=i<4 ? 0u : i-3,size=i<4 ? n : m;
                short *block=i<4 ? out+i*n*n : out+4*n*n+(i-4)*m*m;
                full->dc[c]+=proxy_block(jpeg,c!=0,block,size);
                dc[i]=full->dc[c];
                const int first=dc[i]*(int)jpeg->quant[c!=0][0];
                block[0]=(short)(first<-8192 ? -8192 : first>8191 ? 8191 : first);
            }
            if (jpeg->failed) { full->status=PROXY_READ; return 0; }
            proxy_dc_mcu(jpeg,scale,mx,my,dc);
        }
    }
    return 1;
}

static int proxy_load_rows(struct proxy_full *full,u32 y,u32 rows)
{
    const struct merge_picture *picture=full->picture;
    const u32 from=full->factor*y,count=full->factor*rows;
    if (full->file[7] || !nx_read(full->file,picture->data+from*full->stride,full->source,
                                  count*full->stride)) {
        full->status=PROXY_READ;
        return 0;
    }
    /* The preview rows whose source row is here, as proxy_sample picks them. */
    const u32 step=2*PROXY_HEIGHT;
    while (full->next<PROXY_HEIGHT) {
        while (full->rest>=step) { full->rest-=step; ++full->at; }
        if (full->at>=from+count) break;
        proxy_row(full->rows,picture,full->source+(full->at-from)*full->stride,PROXY_WIDTH,
                  full->preview+3*PROXY_WIDTH*full->next);
        ++full->next;
        full->rest+=2*picture->height;
    }
    return 1;
}

static int proxy_full_load(const struct dcf_jpeg *job,u32 y,u32 rows)
{
    struct proxy_full *full=proxy_making;
    full->top=y;
    if (proxy_progress) proxy_progress(proxy_ratio(100u*(y>>3),job->main_height>>3));
    /* Keep the camera responsive even when both encoder lanes are active.
     * A progress callback alone does not yield to other camera tasks. */
    merge_sleep(3);
    return full->picture->format==MERGE_JPEG ? proxy_load_jpeg(full,y,rows) :
        proxy_load_rows(full,y,rows);
}

/* One row of the copy from `factor` rows of samples: the average, as merge_picture_render
 * takes it, or as it is for TIFF. Inlined with constant format and factor. */
static inline __attribute__((always_inline))
void proxy_average(const unsigned char *data,u32 stride,u32 x,u32 columns,unsigned short *line,
                   u32 format,u32 factor)
{
    const u32 shift=factor==1 ? 0u : factor==2 ? 2u : 4u;
    const u32 drop=format==MERGE_DNG ? 2u : 0u;     /* DNG samples have 16 bits */
    for (u32 i=0;i<columns;++i,line+=3) {
        unsigned sum[3]={0,0,0};
        for (u32 k=0;k<factor;++k) {
            const unsigned char *source=data+k*stride;
            for (u32 j=0,at=factor*(x+i);j<factor;++j,++at) {
                if (format==MERGE_NEFX) {
                    for (u32 c=0;c<3;++c) sum[c]+=proxy_packed(source,3*at+c);
                } else {
                    const unsigned short *p=(const void *)(source+6*at);
                    for (u32 c=0;c<3;++c) sum[c]+=p[c];
                }
            }
        }
        line[0]=(unsigned short)((sum[0]>>shift)>>drop);
        line[1]=(unsigned short)(((sum[1]>>shift)>>drop)<<(format!=MERGE_TIFF));
        line[2]=(unsigned short)((sum[2]>>shift)>>drop);
    }
}

#define PROXY_AVERAGE(format) \
    (factor==1 ? proxy_average(data,full->stride,x,columns,line,format,1) : \
     factor==2 ? proxy_average(data,full->stride,x,columns,line,format,2) : \
     proxy_average(data,full->stride,x,columns,line,format,4))

/* Rows of the merged file to 8 rows of toned RGB. */
static void proxy_fill_rows(struct proxy_full *full,unsigned char *rgb,u32 stride,u32 y,u32 x,
                            u32 columns,unsigned short *line)
{
    const struct merge_picture *picture=full->picture;
    const u32 format=picture->format,factor=full->factor;
    const unsigned char *curve=full->curve;
    for (u32 row=0;row<8;++row) {
        const unsigned char *data=full->source+factor*(y+row-full->top)*full->stride;
        unsigned char *out=rgb+row*stride+3*x;
        if (format==MERGE_TIFF && factor==1) {
            const unsigned char *p=data+6*x+1;
            for (u32 i=0;i<3*columns;++i,p+=2) out[i]=curve[*p];
            continue;
        }
        if (format==MERGE_TIFF) PROXY_AVERAGE(MERGE_TIFF);
        else if (format==MERGE_NEFX) PROXY_AVERAGE(MERGE_NEFX);
        else PROXY_AVERAGE(MERGE_DNG);
        if (format!=MERGE_TIFF) merge_picture_render(picture,line,columns);
        for (u32 i=0;i<3*columns;++i) out[i]=curve[line[i]>>8];
    }
}

/* One pass of the reduced inverse DCT of size 8, 4 or 2, in the Q11 scale of the encoder:
 * the result is sqrt(8)*2048 times the samples of this dimension. */
static inline __attribute__((always_inline))
void proxy_idct_pass(const int in[8],int out[8],u32 n)
{
    if (n==8) {
        const int a=(in[0]+in[4])*2048,b=(in[0]-in[4])*2048;
        const int c=2676*in[2]+1108*in[6],d=1108*in[2]-2676*in[6];
        const int even[4]={a+c,b+d,b-d,a-c};
        const int odd[4]={
            2841*in[1]+2408*in[3]+1609*in[5]+565*in[7],
            2408*in[1]-565*in[3]-2841*in[5]-1609*in[7],
            1609*in[1]-2841*in[3]+565*in[5]+2408*in[7],
            565*in[1]-1609*in[3]+2408*in[5]-2841*in[7]};
        for (u32 i=0;i<4;++i) { out[i]=even[i]+odd[i]; out[7-i]=even[i]-odd[i]; }
    } else if (n==4) {
        const int a=(in[0]+in[2])*2048,b=(in[0]-in[2])*2048;
        const int c=2676*in[1]+1108*in[3],d=1108*in[1]-2676*in[3];
        out[0]=a+c; out[1]=b+d; out[2]=b-d; out[3]=a-c;
    } else {
        out[0]=(in[0]+in[1])*2048;
        out[1]=(in[0]-in[1])*2048;
    }
}

static inline __attribute__((always_inline))
void proxy_idct_n(const short *block,unsigned char *out,u32 stride,u32 n)
{
    int work[64];
    for (u32 x=0;x<n;++x) {
        int in[8],line[8],ac=0;
        for (u32 v=0;v<n;++v) { in[v]=block[v*n+x]; if (v) ac|=in[v]; }
        if (ac) proxy_idct_pass(in,line,n);
        else for (u32 v=0;v<n;++v) line[v]=in[0]*2048;
        for (u32 v=0;v<n;++v) work[8*v+x]=(line[v]+256)>>9;
    }
    for (u32 y=0;y<n;++y) {
        int line[8];
        proxy_idct_pass(work+8*y,line,n);
        /* 8 times 2048 times 4 is left. */
        for (u32 x=0;x<n;++x) out[y*stride+x]=proxy_clamp(((line[x]+(1<<15))>>16)+128);
    }
}

static void proxy_idct(const short *block,unsigned char *out,u32 stride,u32 n)
{
    if (n==8) proxy_idct_n(block,out,stride,8);
    else if (n==4) proxy_idct_n(block,out,stride,4);
    else proxy_idct_n(block,out,stride,2);
}

/* Coefficients of the loaded MCU rows to 8 rows of toned RGB. */
static void proxy_fill_jpeg(struct proxy_full *full,unsigned char *rgb,u32 stride,u32 y,u32 x,
                            u32 columns,struct proxy_lane *lane)
{
    const u32 factor=full->factor,shift=proxy_mcu_shift(factor),size=1u<<shift;
    const u32 n=proxy_luma_size(factor),m=proxy_chroma_size(factor),values=proxy_mcu_values(factor);
    /* Chroma is half the luma size only at x1. */
    const u32 half=factor==1;
    const u32 across=full->picture->width>>4;
    const unsigned char *curve=full->curve;
    for (u32 my=y>>shift;my<<shift<y+8;++my) {
        const u32 top=my<<shift;
        const u32 first=y>top ? y-top : 0,end=y+8<top+size ? y+8-top : size;
        const short *coefficients=(const short *)full->source+
            (my-(full->top>>shift))*across*values;
        for (u32 mx=x>>shift;mx<<shift<x+columns;++mx) {
            const short *mcu=coefficients+mx*values;
            for (u32 by=0;by<2;++by) if (by*n<end && (by+1)*n>first)
                for (u32 bx=0;bx<2;++bx)
                    proxy_idct(mcu+(2*by+bx)*n*n,lane->u.mcu.luma+16*by*n+bx*n,16,n);
            for (u32 c=0;c<2;++c) proxy_idct(mcu+4*n*n+c*m*m,lane->u.mcu.chroma[c],8,m);
            for (u32 row=first;row<end;++row) {
                unsigned char *out=rgb+(top+row-y)*stride+3*(mx<<shift);
                const unsigned char *luma=lane->u.mcu.luma+16*row;
                const u32 chroma=8*(row>>half);
                for (u32 i=0;i<size;++i,out+=3) {
                    const int u=lane->u.mcu.chroma[0][chroma+(i>>half)]-128;
                    const int v=lane->u.mcu.chroma[1][chroma+(i>>half)]-128;
                    const int value=luma[i];
                    out[0]=curve[proxy_clamp(value+((359*v)>>8))];
                    out[1]=curve[proxy_clamp(value-((88*u+183*v)>>8))];
                    out[2]=curve[proxy_clamp(value+((454*u)>>8))];
                }
            }
        }
    }
}

static void proxy_full_fill(const struct dcf_jpeg *job,unsigned char *rgb,u32 stride,u32 y,
                            u32 x,u32 columns,unsigned number)
{
    (void)job;
    struct proxy_full *full=proxy_making;
    if (full->picture->format==MERGE_JPEG)
        proxy_fill_jpeg(full,rgb,stride,y,x,columns,&full->lane[number]);
    else proxy_fill_rows(full,rgb,stride,y,x,columns,full->lane[number].u.line);
}

static void proxy_full_done(const struct dcf_jpeg *job)
{
    (void)job;
    struct proxy_full *full=proxy_making;
    if (full->picture->format==MERGE_JPEG)
        proxy_bilinear(full->jpeg->image,full->preview,PROXY_WIDTH,PROXY_HEIGHT);
    proxy_tone(full->picture,full->preview,PROXY_WIDTH*PROXY_HEIGHT*3);
}

/* Returns a proxy stage. factor: merged pixels per pixel of the copy, in each direction. */
static u32 proxy_save_full(const struct merge_picture *picture,u32 factor,u32 limit,int coarse,
                           struct dcf_jpeg_state *state)
{
    const u32 width=factor==1 ? picture->width : picture->width>>(factor==2 ? 1 : 2);
    const u32 height=factor==1 ? picture->height : picture->height>>(factor==2 ? 1 : 2);
    const int jpeg=picture->format==MERGE_JPEG;
    const u32 stride=jpeg ? 0 : proxy_stride(picture);
    /* One 4:2:2 MCU row per pass. A 4:2:0 JPEG source needs a full 16-row MCU. */
    const u32 rows=jpeg ? PROXY_JPEG_ROWS : PROXY_FULL_ROWS;
    const u32 source=jpeg ?
        (rows>>proxy_mcu_shift(factor))*(picture->width>>4)*proxy_mcu_values(factor)*2 :
        rows*factor*stride;

    struct z72_buffer pixels={0},transfer={0},storage={0},input={0},decoder={0};
    u32 status=PROXY_MEMORY;
    if (z72_buffer_acquire(&pixels,PROXY_WIDTH*PROXY_HEIGHT*3,Z72_LOCAL_ONLY) &&
        z72_buffer_acquire(&transfer,DCF_JPEG_CHUNK+DCF_JPEG_CONTEXT,Z72_LOCAL_ONLY) &&
        z72_buffer_acquire(&storage,sizeof(struct proxy_full),Z72_LOCAL_ONLY) &&
        z72_buffer_acquire(&input,source+PROXY_ROW_SLACK,Z72_LOCAL_ONLY) &&
        z72_buffer_acquire(&decoder,jpeg ? sizeof(struct proxy_jpeg) : sizeof(struct proxy_rows),
                           Z72_LOCAL_ONLY))
        status=0;
    if (!status) {
        struct proxy_full *full=(void *)storage.data;
        full->picture=picture;
        full->preview=pixels.data;
        full->source=input.data;
        full->width=width;
        full->height=height;
        full->factor=factor;
        full->stride=stride;
        full->top=full->status=full->next=full->at=0;
        full->rest=picture->height;
        for (u32 c=0;c<3;++c) full->dc[c]=0;
        proxy_curve(picture,full->curve);
        full->rows=(void *)decoder.data;
        full->jpeg=(void *)decoder.data;
        if (!jpeg) {
            proxy_edges(full->rows,picture,PROXY_WIDTH);
            merge_picture_render(picture,full->rows->line,0);    /* tables, on one core */
        }
        status=PROXY_READ;
        if (card_open(full->file,picture->path)) {
            status=jpeg ? proxy_jpeg_open(full->jpeg,full->file,picture) : 0;
            if (!status) {
                static const struct dcf_jpeg_bands alone={
                    .load=proxy_full_load,.fill=proxy_full_fill,.done=proxy_full_done};
                struct dcf_jpeg_bands bands=alone;
                bands.rows=rows;
                bands.parallel=proxy_parallel;
                proxy_making=full;
                proxy_transfer=transfer.data;
                const struct dcf_jpeg job={
                    .pixels=pixels.data,.width=PROXY_WIDTH,.height=PROXY_HEIGHT,.step=3,
                    .main_width=width,.main_height=height,
                    .main_limit=limit,.preview_limit=PROXY_PREVIEW_LIMIT,
                    .drive=picture->path[0],.allowed=proxy_allowed,.exif=proxy_exif,
                    .mark=proxy_mark,.arg=picture,.stage=proxy_copy,
                    .context=transfer.data+DCF_JPEG_CHUNK,.bands=&bands,.coarse=coarse,
                    .state=state,
                };
                status=dcf_jpeg_save(&job) ? 0 : proxy_stopped() ? PROXY_CANCELLED :
                    full->status ? full->status : PROXY_WRITER;
                if (state->noticed)
                    z72_photo_publish_image_native(DCF_JPEG_EVENT,(u32)state->notice);
            }
            if (!card_close(full->file) && !status && !state->id) status=PROXY_READ;
        }
    }
    z72_buffer_release(&decoder);
    z72_buffer_release(&input);
    z72_buffer_release(&storage);
    z72_buffer_release(&transfer);
    z72_buffer_release(&pixels);
    return status;
}

/* The large copies, largest first. PROXY_MEMORY: none fitted. */
static u32 proxy_save_large(const struct merge_picture *picture,struct dcf_jpeg_state *state)
{
    const u32 scale=picture->width==NX_IMAGE_WIDTH && picture->height==NX_IMAGE_HEIGHT ? 1u :
        picture->width==2*NX_IMAGE_WIDTH && picture->height==2*NX_IMAGE_HEIGHT ? 2u : 0u;
    if (!scale) return PROXY_MEMORY;
    static const struct { u32 divide,limit; } tiers[]={
        {1,PROXY_FULL_LIMIT},{1,PROXY_FULL_SMALL_LIMIT},{2,PROXY_QUARTER_LIMIT}};
    for (u32 i=0;i<sizeof(tiers)/sizeof(*tiers);++i) {
        const u32 factor=scale*tiers[i].divide;
        for (int coarse=0;coarse<2;++coarse) {
            *state=(struct dcf_jpeg_state){0};
            u32 status=proxy_save_full(picture,factor,tiers[i].limit,coarse,state);
            if (status==PROXY_WRITER && state->stage==DCF_JPEG_ENCODE && state->status && !coarse)
                continue;               /* too many bytes: coarser quantizers */
            if (status==PROXY_MEMORY || (status==PROXY_WRITER &&
                    (state->stage==DCF_JPEG_WORKSPACE || state->stage==DCF_JPEG_ENCODE))) break;
            __atomic_store_n(&proxy_width,picture->width>>(factor>>1),__ATOMIC_RELAXED);
            return status;
        }
    }
    return PROXY_MEMORY;
}

/* Returns a proxy stage. PROXY_MEMORY and PROXY_WRITER with a full buffer allow a smaller retry. */
static u32 proxy_save_size(const struct merge_picture *picture,unsigned width,unsigned height,
                           struct dcf_jpeg_state *state)
{
    const u32 limit=width==PROXY_WIDTH ? PROXY_LIMIT : PROXY_SMALL_LIMIT;
    struct z72_buffer storage={0},transfer={0};
    if (!z72_buffer_acquire(&storage,width*height*3,Z72_LOCAL_ONLY)) return PROXY_MEMORY;
    u32 status=picture->format==MERGE_JPEG ? proxy_decode(picture,storage.data,width,height) :
        proxy_sample(picture,storage.data,width,height);
    if (!status && !z72_buffer_acquire(&transfer,DCF_JPEG_CHUNK+DCF_JPEG_CONTEXT,Z72_LOCAL_ONLY))
        status=PROXY_MEMORY;
    if (!status) {
        proxy_tone(picture,storage.data,width*height*3);
        proxy_transfer=transfer.data;
        const struct dcf_jpeg job={
            .pixels=storage.data,.width=width,.height=height,.step=3,
            .main_width=width,.main_height=height,
            .main_limit=limit,.preview_limit=limit,
            .drive=picture->path[0],.allowed=proxy_allowed,.exif=proxy_exif,.mark=proxy_mark,.arg=picture,
            .stage=proxy_copy,.context=transfer.data+DCF_JPEG_CHUNK,.state=state,
        };
        status=dcf_jpeg_save(&job) ? 0 : proxy_stopped() ? PROXY_CANCELLED : PROXY_WRITER;
        /* The native catalogue only: no observer may treat the proxy as a new shot. */
        if (state->noticed) z72_photo_publish_image_native(DCF_JPEG_EVENT,(u32)state->notice);
    }
    z72_buffer_release(&transfer);
    z72_buffer_release(&storage);
    return status;
}

static u32 proxy_publish(const struct merge_picture *picture,struct dcf_jpeg_state *state)
{
    *state=(struct dcf_jpeg_state){0};
    if (proxy_stopped()) return PROXY_CANCELLED;
    u32 status=proxy_save_large(picture,state);
    if (status!=PROXY_MEMORY) return status;
    *state=(struct dcf_jpeg_state){0};
    __atomic_store_n(&proxy_width,PROXY_WIDTH,__ATOMIC_RELAXED);
    status=proxy_save_size(picture,PROXY_WIDTH,PROXY_HEIGHT,state);
    if (status==PROXY_MEMORY || (status==PROXY_WRITER &&
            (state->stage==DCF_JPEG_WORKSPACE || state->stage==DCF_JPEG_ENCODE)))
        status=proxy_save_size(picture,PROXY_SMALL_WIDTH,PROXY_SMALL_HEIGHT,state);
    return status;
}

unsigned merge_proxy_publish(const struct merge_picture *picture,int (*stop_requested)(void),
                             struct dcf_jpeg_state *state,void (*progress)(unsigned percent),
                             void (*parallel)(void (*run)(void *,unsigned),void *arg))
{
    proxy_stop=stop_requested;
    proxy_progress=progress;
    proxy_parallel=parallel;
    return proxy_publish(picture,state);
}

static u32 proxy_run(void)
{
    const struct merge_picture *picture=merge_picture_last();
    if (!picture) return PROXY_NONE;
    merge_import_forget(picture->path);
    u32 status=proxy_publish(picture,&proxy_state);
    if (status) return status;
    struct merge_big_file file;
    status=z72_photo_powering_off() ? PROXY_CANCELLED :
        !merge_big_file_identify(picture->path,&file) ? PROXY_IDENTIFY :
        merge_link_add(proxy_state.id,&file) ? PROXY_LINKED : PROXY_LINK;
    /* The photo exists without a link: do not make another one for this file. */
    if (status!=PROXY_LINKED) merge_import_skip(picture->path);
    else {
        merge_import_current(picture->path,proxy_stop);
        if (merge_auto_import_enabled()) merge_import_wake();
    }
    return status;
}

void merge_proxy_save(int (*stop_requested)(void),void (*progress)(unsigned percent),
                      void (*parallel)(void (*run)(void *,unsigned),void *arg))
{
    const u32 start=merge_tick();
    proxy_stop=stop_requested;
    proxy_progress=progress;
    proxy_parallel=parallel;
    proxy_state=(struct dcf_jpeg_state){0};
    proxy_result(PROXY_NONE);
    proxy_result(proxy_run());
    __atomic_store_n(&proxy_ms,merge_tick()-start,__ATOMIC_RELAXED);
}

#ifdef Z72_PIXEL_MERGE_PEER
void merge_proxy_log(struct z72_diagnostic_log *log)
{
    static const char *const stages[]={"none","cancelled","memory","read","format","writer",
        "identify","link","linked"};
    z72_diagnostics_text(log,"proxy",stages[__atomic_load_n(&proxy_stage,__ATOMIC_RELAXED)]);
    /* Stage of the DCF writer (dcf_jpeg.h) and the status of the call that failed there. */
    z72_diagnostics_u32(log,"proxy_writer",__atomic_load_n(&proxy_state.stage,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"proxy_status",__atomic_load_n(&proxy_state.status,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"proxy_id",__atomic_load_n(&proxy_state.id,__ATOMIC_RELAXED));
    /* Width of the main image of the last photo. */
    z72_diagnostics_u32(log,"proxy_width",__atomic_load_n(&proxy_width,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"proxy_ms",__atomic_load_n(&proxy_ms,__ATOMIC_RELAXED));
}
#endif
