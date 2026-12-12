/* SPDX-License-Identifier: MIT
 * JPEG/MPF encoding adapted from tylermcm's Z 7 II screenshot PR #13.
 * Reuses the pixel merge JPEG encoder and the native photo file lifecycle. */
#include "screenshots.h"
#include "card_read.h"
#include "dcim_catalog.h"
#include "diagnostics.h"
#include "exif_ifd.h"
#include "extension_settings.h"
#include "nef_file.h"
#include "photo_capture_hooks.h"

typedef z72_u32 u32;
#define CALL Z72_CARD_CALL
enum { MERGE_WIDTH=SHOT_WIDTH, MERGE_HEIGHT=SHOT_HEIGHT, MERGE_HEADER_BYTES=1024,
       MERGE_OUTPUT_ERROR=1, MERGE_CANCELLED=2 };
enum { MAIN_LIMIT=2*1024*1024, THUMB_LIMIT=32768, SMALL_LIMIT=262144,
       PREVIEW_LIMIT=524288, MPF_BYTES=128, JPEG_MAX_WIDTH=3840,
       EXIF_PREFIX=12+MERGE_HEADER_BYTES, PHOTO_CONTEXT_BYTES=0x2870, PHOTO_DATE_OFFSET=0x2864 };
enum { JPEG_NONE, JPEG_GUARD, JPEG_DATE, JPEG_WORKSPACE, JPEG_ENCODE, JPEG_RESERVE,
       JPEG_ID, JPEG_OBJECT, JPEG_DESTINATION, JPEG_OPEN, JPEG_WRITE, JPEG_FINALIZE,
       JPEG_METADATA, JPEG_READY };
enum { FILE_MISSING=0x043a0084u, PHOTO_SAVED_EVENT=0x041f0002u };
enum { NOTICE_EMPTY, NOTICE_COPYING, NOTICE_READY };
static u32 jpeg_stage,jpeg_status,jpeg_id;
static u32 notice_id,notice_state,notice_payload[5];

struct merge_metadata {
    unsigned char date[12];
    u32 thumbnail_bytes;
};

/* The screenshot worker owns this encoder and the output buffer until finish. */
static struct {
    unsigned char *data;
    u32 used,capacity;
} stream;

static int jpeg_result(u32 stage,u32 status)
{
    __atomic_store_n(&jpeg_status,status,__ATOMIC_RELAXED);
    __atomic_store_n(&jpeg_stage,stage,__ATOMIC_RELAXED);
    return stage==JPEG_READY;
}

static unsigned merge_ratio(unsigned numerator,unsigned denominator)
{
    unsigned quotient=0;
    for (unsigned bit=1u<<16;bit;bit>>=1) {
        unsigned trial=quotient|bit;
        if (trial*denominator<=numerator) quotient=trial;
    }
    return quotient;
}
static unsigned merge_abs(int value) { return value<0 ? (unsigned)-value : (unsigned)value; }
static inline u32 merge_tick(void) { return CALL(0x1062e59du,u32,void)(); }
static int merge_write(int file,const void *data,unsigned bytes)
{
    (void)file;
    if (bytes>stream.capacity-stream.used) return 0;
    const unsigned char *source=data;
    for (u32 i=0;i<bytes;++i) stream.data[stream.used+i]=source[i];
    stream.used+=bytes;
    return 1;
}

static unsigned exif_ascii(struct merge_tiff_ifd *ifd,const char *text)
{
    unsigned bytes=1;while (text[bytes-1]) ++bytes;
    return merge_tiff_data(ifd,(const unsigned char *)text,bytes);
}
static void shot_timestamp(char out[20],const unsigned char shot_date[12])
{
    u32 parts[]={shot_date[0]|((u32)shot_date[1]<<8),shot_date[2],shot_date[3],
                 shot_date[4],shot_date[5],shot_date[6]};
    const unsigned char positions[]={0,5,8,11,14,17};
    const char format[]="0000:00:00 00:00:00";
    for (u32 i=0;i<20;++i) out[i]=format[i];
    for (u32 n=0;n<6;++n) {
        unsigned digits=n ? 2 : 4,value=parts[n];
        for (unsigned d=digits;d;--d) { out[positions[n]+d-1]=(char)('0'+value%10);value/=10; }
    }
}
static void merge_jpeg_exif(unsigned char *header,unsigned width,unsigned height,
                            unsigned orientation,const struct merge_metadata *metadata)
{
    for (unsigned i=0;i<MERGE_HEADER_BYTES;++i) header[i]=0;
    z72_exif_put(header,0x002a4949u,4);z72_exif_put(header+4,8,4);
    unsigned values=640;
    struct merge_tiff_ifd image={header,8,10,&values},exif={header,224,226,&values};
    struct merge_tiff_ifd interop={header,384,386,&values},thumb={header,480,482,&values};
    char date[20];shot_timestamp(date,metadata->date);
    unsigned stamp=merge_tiff_data(&image,(const unsigned char *)date,sizeof(date));
    static const unsigned char resolution[]={72,0,0,0,1,0,0,0};
    unsigned dpi=merge_tiff_data(&image,resolution,sizeof(resolution));
    merge_tiff_tag(&image,0x10f,2,6,exif_ascii(&image,"NIKON"));
    merge_tiff_tag(&image,0x110,2,12,exif_ascii(&image,"NIKON Z 7_2"));
    merge_tiff_tag(&image,0x112,3,1,orientation);
    merge_tiff_tag(&image,0x11a,5,1,dpi);merge_tiff_tag(&image,0x11b,5,1,dpi);
    merge_tiff_tag(&image,0x128,3,1,2);
    merge_tiff_tag(&image,0x131,2,27,exif_ascii(&image,"z7ii-extensions screenshot"));
    merge_tiff_tag(&image,0x132,2,20,stamp);merge_tiff_tag(&image,0x213,3,1,1);
    merge_tiff_tag(&image,0x8769,4,1,exif.start);merge_tiff_finish(&image);
    merge_tiff_tag(&exif,0x9000,7,4,0x31333230u);
    merge_tiff_tag(&exif,0x9003,2,20,stamp);
    merge_tiff_tag(&exif,0x9101,7,4,0x00030201u);
    merge_tiff_tag(&exif,0xa000,7,4,0x30303130u);
    merge_tiff_tag(&exif,0xa001,3,1,1);
    merge_tiff_tag(&exif,0xa002,4,1,width);merge_tiff_tag(&exif,0xa003,4,1,height);
    merge_tiff_tag(&exif,0xa005,4,1,interop.start);merge_tiff_finish(&exif);
    merge_tiff_tag(&interop,1,2,4,0x00383952u);
    merge_tiff_tag(&interop,2,7,4,0x30303130u);merge_tiff_finish(&interop);
    if (metadata->thumbnail_bytes) {
        z72_exif_put(header+image.next,thumb.start,4);
        merge_tiff_tag(&thumb,0x103,3,1,6);merge_tiff_tag(&thumb,0x112,3,1,1);
        merge_tiff_tag(&thumb,0x11a,5,1,dpi);merge_tiff_tag(&thumb,0x11b,5,1,dpi);
        merge_tiff_tag(&thumb,0x128,3,1,2);
        merge_tiff_tag(&thumb,0x201,4,1,MERGE_HEADER_BYTES);
        merge_tiff_tag(&thumb,0x202,4,1,metadata->thumbnail_bytes);merge_tiff_finish(&thumb);
    }
}
#include "../pixel_merge/jpeg.h"

/* DCF thumbnails require 4:2:2: two Y blocks and one each of Cb/Cr per 16x8 MCU.
 * Reuse the merge encoder's DCT, quantization, Huffman and byte-stuffing code. */
static void shot_mcu422(struct merge_jpeg *jpeg,const unsigned char *start,unsigned stride)
{
    short blocks[4][64];
    for (unsigned y=0;y<8;++y) for (unsigned x=0;x<8;++x) {
        const unsigned char *p=start+y*stride+6*x;
        unsigned block=x>>2,index=8*y+2*(x&3);
        blocks[block][index]=merge_jpeg_luma(p);blocks[block][index+1]=merge_jpeg_luma(p+3);
        int r=p[0]+p[3],g=p[1]+p[4],b=p[2]+p[5];
        blocks[2][8*y+x]=(short)((-43*r-85*g+128*b+255)>>9);
        blocks[3][8*y+x]=(short)((128*r-107*g-21*b+255)>>9);
    }
    merge_jpeg_block(jpeg,blocks[0],0);merge_jpeg_block(jpeg,blocks[1],0);
    merge_jpeg_block(jpeg,blocks[2],1);merge_jpeg_block(jpeg,blocks[3],2);
}
struct jpeg_workspace {
    _Alignas(64) unsigned char encoder[sizeof(struct merge_jpeg)+3*8*JPEG_MAX_WIDTH];
    unsigned short columns[JPEG_MAX_WIDTH];
    unsigned char main[MAIN_LIMIT],thumb[THUMB_LIMIT],small[SMALL_LIMIT],preview[PREVIEW_LIMIT];
    unsigned char mpf[MPF_BYTES];
    _Alignas(8) unsigned char context[PHOTO_CONTEXT_BYTES];
};

struct jpeg_pixels {
    const unsigned char *rgba;
    u32 width,height;
    int gui_only;
};

static u32 shot_encode(struct jpeg_workspace *work,const struct jpeg_pixels *src,
                       const struct merge_metadata *metadata,u32 width,u32 height,
                       unsigned char *out,u32 capacity)
{
    struct merge_jpeg *jpeg=(void *)work->encoder;
    unsigned stride=(width+15)&~15u;
    unsigned fit_width=width,fit_height=merge_ratio(src->height*width,src->width);
    if (fit_height>height) { fit_height=height;fit_width=merge_ratio(src->width*height,src->height); }
    if (!fit_width || !fit_height || stride>JPEG_MAX_WIDTH) return 0;
    unsigned left=(width-fit_width)/2,top=(height-fit_height)/2;
    for (unsigned x=0;x<stride;++x) {
        unsigned dx=x<width ? x : width-1;
        work->columns[x]=dx<left || dx>=left+fit_width ? 0xffffu :
            merge_ratio((dx-left)*src->width,fit_width);
    }
    stream.data=out;
    stream.used=0;
    stream.capacity=capacity;
    merge_jpeg_header_sampling(jpeg,width,height,1,metadata,1);
    for (unsigned y=0;y<height;y+=8) {
        if (!screenshots_can_write(src->gui_only)) return 0;
        for (unsigned dy=0;dy<8;++dy) {
            unsigned yy=y+dy<height ? y+dy : height-1;
            unsigned sy=yy<top || yy>=top+fit_height ? 0xffffu :
                merge_ratio((yy-top)*src->height,fit_height);
            for (unsigned x=0;x<stride;++x) {
                unsigned char *dest=jpeg->rgb+3*(dy*stride+x);
                unsigned sx=work->columns[x];
                if (sy==0xffffu || sx==0xffffu) {
                    dest[0]=dest[1]=dest[2]=0;
                    continue;
                }
                const unsigned char *source=src->rgba+4*(sy*src->width+sx);
                for (unsigned c=0;c<3;++c) dest[c]=source[c];
            }
        }
        for (unsigned x=0;x<width;x+=16) {
            shot_mcu422(jpeg,jpeg->rgb+3*x,stride*3);
            if (jpeg->used>MERGE_JPEG_BUFFER-MERGE_JPEG_MCU_MAX && !merge_jpeg_flush(0,jpeg)) return 0;
        }
    }
    return merge_jpeg_finish(0,jpeg) ? stream.used : 0;
}

static u32 shot_preview(struct jpeg_workspace *work,const struct jpeg_pixels *pixels,
                        const struct merge_metadata *metadata,u32 width,u32 height,
                        unsigned char *out,u32 capacity)
{
    u32 used=shot_encode(work,pixels,metadata,width,height,out,capacity);
    if (used<=EXIF_PREFIX) return 0;
    /* Keep the embedded JPEG's SOI and move its coding tables after it. */
    used-=EXIF_PREFIX-2;
    for (u32 i=2;i<used;++i) out[i]=out[i+EXIF_PREFIX-2];
    return used;
}

static void jpeg_put16(unsigned char *p,u32 value) { z72_exif_put(p,value,2); }
static void jpeg_put32(unsigned char *p,u32 value) { z72_exif_put(p,value,4); }

static void shot_mpf(unsigned char marker[MPF_BYTES],u32 primary_bytes,
                     u32 thumb_bytes,u32 small_bytes,u32 preview_bytes)
{
    for (u32 i=0;i<MPF_BYTES;++i) marker[i]=0;
    marker[0]=255;marker[1]=0xe2;marker[3]=MPF_BYTES-2;
    marker[4]='M';marker[5]='P';marker[6]='F';
    unsigned char *t=marker+8;
    jpeg_put32(t,0x002a4949u);jpeg_put32(t+4,8);jpeg_put16(t+8,3);
    jpeg_put16(t+10,0xb000);jpeg_put16(t+12,7);jpeg_put32(t+14,4);jpeg_put32(t+18,0x30303130u);
    jpeg_put16(t+22,0xb001);jpeg_put16(t+24,4);jpeg_put32(t+26,1);jpeg_put32(t+30,3);
    jpeg_put16(t+34,0xb002);jpeg_put16(t+36,7);jpeg_put32(t+38,48);jpeg_put32(t+42,50);
    u32 primary=primary_bytes+thumb_bytes+MPF_BYTES;
    u32 origin=12+MERGE_HEADER_BYTES+thumb_bytes+8;
    jpeg_put32(t+50,0xa0030000u);jpeg_put32(t+54,primary);jpeg_put16(t+62,2);jpeg_put16(t+64,3);
    jpeg_put32(t+66,0x40010001u);jpeg_put32(t+70,small_bytes);jpeg_put32(t+74,primary-origin);
    jpeg_put32(t+82,0x40010002u);jpeg_put32(t+86,preview_bytes);jpeg_put32(t+90,primary+small_bytes-origin);
}

int screenshots_defer_image(u32 event,u32 argument)
{
    u32 id=__atomic_load_n(&notice_id,__ATOMIC_ACQUIRE);
    if (event!=PHOTO_SAVED_EVENT || !id || (argument&3u) ||
        argument<0xb0000000u || argument>0xc0000000u-sizeof(notice_payload)) return 0;
    const u32 *notice=(const void *)argument;
    if (notice[0]!=id) return 0;
    u32 expected=NOTICE_EMPTY;
    if (__atomic_compare_exchange_n(&notice_state,&expected,NOTICE_COPYING,0,
                                    __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        for (u32 i=0;i<sizeof(notice_payload)/sizeof(*notice_payload);++i) notice_payload[i]=notice[i];
        __atomic_store_n(&notice_state,NOTICE_READY,__ATOMIC_RELEASE);
    }
    return 1;
}

static int shot_path_ready(u32 object,u32 id,char drive)
{
    char path[32];
    const char *source=CALL(0x10567f61u,const char *,u32)(object);
    if ((u32)source<0xb0000000u || (u32)source>0xc0000000u-sizeof(path)) return 0;
    u32 length=0;
    while (length<sizeof(path)-1 && source[length]) {
        path[length]=source[length];
        ++length;
    }
    path[length]=0;
    if (length!=29 || path[0]!=drive || !nx_equal((const unsigned char *)path+1,
        (const unsigned char *)":\\DCIM\\",7) || path[16]!='\\' ||
        !nx_equal((const unsigned char *)path+25,(const unsigned char *)".JPG",4) ||
        !valid_path(path+3,1)) return 0;
    u32 folder=0,number=0;
    for (u32 i=8;i<11;++i) {
        if (path[i]<'0' || path[i]>'9') return 0;
        folder=folder*10+(unsigned)(path[i]-'0');
    }
    for (u32 i=21;i<25;++i) {
        if (path[i]<'0' || path[i]>'9') return 0;
        number=number*10+(unsigned)(path[i]-'0');
    }
    if (folder!=dcim_id_folder(id) || number!=((id>>5)&0x3fffu) ||
        screenshots_file_status(path)!=FILE_MISSING) return 0;
    path[26]='N';path[27]='E';path[28]='F';
    return screenshots_file_status(path)==FILE_MISSING;
}

static u32 shot_write(u32 object,const unsigned char *data,u32 bytes,int gui_only)
{
    while (bytes) {
        if (!screenshots_can_write(gui_only)) return 0;
        u32 count=bytes>65536 ? 65536 : bytes,actual=0;
        const struct { u32 kind;const void *address;u32 capacity; } request={1,data,count};
        publish((void *)data,count);
        u32 status=CALL(0x10567dadu,u32,u32,const void *,u32,u32 *)(object,&request,count,&actual);
        if (status!=FS_OK || actual!=count) return status==FS_OK ? 0 : status;
        data+=count;
        bytes-=count;
    }
    return FS_OK;
}

struct jpeg_segment { const unsigned char *data; u32 bytes; };

static int shot_store(unsigned char *context,const struct merge_metadata *metadata,
                      const struct jpeg_segment segments[6],char drive,int gui_only)
{
    if (!screenshots_can_write(gui_only) || extension_settings_module_drive()!=drive)
        return jpeg_result(JPEG_GUARD,0);
    u32 bytes=0;
    for (u32 i=0;i<6;++i) bytes+=segments[i].bytes;
    _Alignas(8) u32 spec[10]={1},reserved[7]={0},date[2]={0};
    unsigned char flags[4]={0};
    spec[4]=bytes;
    u32 status=CALL(0x10509b5bu,u32,void *,const void *)(date,metadata->date);
    if (status) return jpeg_result(JPEG_DATE,status);

    /* Stock DCF operation 2 reserves one ordinary JPEG on the module card. */
    status=CALL(0x10507991u,u32,u32,u32,void *,void *,void *,void *)(
        drive-'A',2,flags,date,spec,reserved);
    if (status!=FS_OK) return jpeg_result(JPEG_RESERVE,status);
    u32 id=reserved[2];
    if (reserved[0]!=1 || reserved[1]!=1 || !dcim_card_id(id) ||
        dcim_id_card(id)!=(u32)(drive-'A') || (id&15u) ||
        !CALL(0x105094e5u,u32,u32)(id)) return jpeg_result(JPEG_ID,id);
    __atomic_store_n(&jpeg_id,id,__ATOMIC_RELAXED);
    int stage=JPEG_OBJECT;
    u32 object=CALL(0x10567c09u,u32,u32)(id);
    status=0;
    if (!object) goto cancel;
    stage=JPEG_DESTINATION;
    if (!shot_path_ready(object,id,drive)) goto release;
    stage=JPEG_GUARD;
    if (!screenshots_can_write(gui_only) || extension_settings_module_drive()!=drive) goto release;
    stage=JPEG_OPEN;
    status=CALL(0x10567cafu,u32,u32)(object);
    if (status!=FS_OK) goto release;

    for (u32 i=0;i<6 && status==FS_OK;++i)
        status=shot_write(object,segments[i].data,segments[i].bytes,gui_only);
    if (status==FS_OK && !screenshots_can_write(gui_only)) status=0;

    /* Native finalizer owns the open reference and its failed-write cleanup. */
    _Alignas(8) u32 record[14]={0};
    record[0]=id;
    record[2]=(u32)context;
    record[6]=status==FS_OK ? bytes : 0;
    __atomic_store_n(&notice_state,NOTICE_EMPTY,__ATOMIC_RELEASE);
    __atomic_store_n(&notice_id,id,__ATOMIC_RELEASE);
    u32 finalized=CALL(0x104ef467u,u32,u32,u32,void *)(object,status==FS_OK ? 0 : 3,record);

    if (status!=FS_OK || finalized) {
        __atomic_store_n(&notice_id,0,__ATOMIC_RELEASE);
        return status!=FS_OK ? jpeg_result(JPEG_WRITE,status) : jpeg_result(JPEG_FINALIZE,finalized);
    }

    /* Reparse the closed file before delivering its native notice. A JPEG
     * already committed by the finalizer remains on card if parsing fails. */
    object=CALL(0x10567c09u,u32,u32)(id);
    status=0;
    if (object) {
        CALL(0x10567fffu,void,u32)(object);
        CALL(0x1056788bu,void,u32)(object);
        status=CALL(0x1055e1a1u,u32,u32)(id);
    }
    __atomic_store_n(&notice_id,0,__ATOMIC_RELEASE);
    if (status!=1) return jpeg_result(JPEG_METADATA,status);
    if (__atomic_load_n(&notice_state,__ATOMIC_ACQUIRE)==NOTICE_READY)
        z72_photo_publish_image(PHOTO_SAVED_EVENT,(u32)notice_payload);
    return jpeg_result(JPEG_READY,0);

release:
    CALL(0x1056788bu,void,u32)(object);
cancel:
    CALL(0x105070fdu,void,u32)(id);
    return jpeg_result(stage,status);
}

int screenshots_save_jpeg(unsigned char *bitmap,u32 width,u32 height,int gui_only)
{
    __atomic_store_n(&jpeg_id,0,__ATOMIC_RELAXED);
    char drive=extension_settings_module_drive();
    if ((drive!='A' && drive!='B') || !screenshots_can_write(gui_only) ||
        !z72_photo_capture_hooks_active()) return jpeg_result(JPEG_GUARD,0);
    struct merge_metadata metadata={0};
    if (!CALL(0x103dbfd7u,u32,void *,void *)(0,metadata.date)) return jpeg_result(JPEG_DATE,0);
    const unsigned char *date=metadata.date;
    u32 year=date[0]|((u32)date[1]<<8);
    if (year<1980 || year>2107 || !date[2] || date[2]>12 || !date[3] || date[3]>31 ||
        date[4]>23 || date[5]>59 || date[6]>59) return jpeg_result(JPEG_DATE,0);

    /* After composing, unused space after the bitmap can host the codec. */
    u32 used=(SHOT_HEADER+width*height*4+63u)&~63u;
    void *owner=0;
    struct jpeg_workspace *work=used<=SHOT_BMP_CAPACITY &&
        sizeof(*work)<=SHOT_BMP_CAPACITY-used ? (void *)(bitmap+used) : nx_alloc(sizeof(*work),&owner);
    if (!work) return jpeg_result(JPEG_WORKSPACE,0);
    const struct jpeg_pixels pixels={bitmap+SHOT_HEADER,width,height,gui_only};
    u32 thumb=shot_preview(work,&pixels,&metadata,160,120,work->thumb,sizeof(work->thumb));
    u32 small=thumb ? shot_preview(work,&pixels,&metadata,640,424,work->small,sizeof(work->small)) : 0;
    u32 preview=small ? shot_preview(work,&pixels,&metadata,1620,1080,work->preview,sizeof(work->preview)) : 0;
    metadata.thumbnail_bytes=thumb;
    u32 scale=width==SHOT_WIDTH ? 3 : 2;
    u32 main=preview ? shot_encode(work,&pixels,&metadata,width*scale,height*scale,work->main,sizeof(work->main)) : 0;
    int success=0;
    if (main>EXIF_PREFIX) {
        u32 app1=MERGE_HEADER_BYTES+8+thumb;
        work->main[4]=(unsigned char)(app1>>8);
        work->main[5]=(unsigned char)app1;
        shot_mpf(work->mpf,main,thumb,small,preview);
        for (u32 i=0;i<sizeof(work->context);++i) work->context[i]=0;
        for (u32 i=0;i<sizeof(metadata.date);++i) work->context[PHOTO_DATE_OFFSET+i]=metadata.date[i];
        const struct jpeg_segment segments[]={
            {work->main,EXIF_PREFIX},{work->thumb,thumb},{work->mpf,sizeof(work->mpf)},
            {work->main+EXIF_PREFIX,main-EXIF_PREFIX},{work->small,small},{work->preview,preview},
        };
        success=shot_store(work->context,&metadata,segments,drive,gui_only);
    } else jpeg_result(JPEG_ENCODE,0);
    stream.data=0;
    if (owner) CALL(0x1034fe7fu,void,void *)(owner);
    return success;
}

void screenshots_jpeg_collect(struct z72_diagnostic_log *log)
{
    static const char *const stages[]={"none","guard","date","workspace","encode","reserve",
        "identity","object","destination","open","write","finalize","metadata","registered"};
    z72_diagnostics_text(log,"jpeg",stages[__atomic_load_n(&jpeg_stage,__ATOMIC_RELAXED)]);
    z72_diagnostics_u32(log,"jpeg_status",__atomic_load_n(&jpeg_status,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"jpeg_id",__atomic_load_n(&jpeg_id,__ATOMIC_RELAXED));
}
