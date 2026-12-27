/* SPDX-License-Identifier: MIT */
#include "inline_call.h"
#include "aspect.h"

typedef z72_u32 u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include "playback_zoom_log.h"

enum {
    JPEG_DCF_TYPE=0, NEF_DCF_TYPE=1, DCF_TYPE_MASK=15,
    FULL_PREVIEW=1, SMALL_PREVIEW=4, LARGE_PREVIEW=5,
    IMAGE_SIZE=0x398, PREVIEW_SIZE=0x39c,
    DECODE_RECORDS=6, DECODE_WORDS=6, WHOLE_PHOTO_MS=1000
};
_Static_assert(ZOOM_LOG_RECORDS==DECODE_RECORDS && ZOOM_LOG_RECORD_WORDS==DECODE_WORDS,"The log keeps all records");

static u32 installing,ready;
static enum z72_inline_result size_hook,decode_hook;

__attribute__((naked)) static u32 native_size(u8 *file __attribute__((unused)))
{
    __asm__ volatile("push.w {r2-r8,r9,r10,lr}\n ldr.w pc,1f\n .balign 4\n 1: .word 0x1055f0bb");
}

__attribute__((naked)) static u32 native_decode(u8 *file __attribute__((unused)))
{
    __asm__ volatile("push.w {r4-r8,lr}\n ldr.w pc,1f\n .balign 4\n 1: .word 0x1056587b");
}

static int ram(const void *p,u32 bytes)
{
    const u32 address=(u32)p;
    return address>=0xb0000000u && address<=0xc0000000u-bytes && !(address&3u);
}

/* Before native code has filled a structure, or for the log, a pointer in it can
 * be anything. Look at the memory only if the page table maps it. */
static int readable(const void *p,u32 bytes)
{
    if (!ram(p,bytes)) return 0;
    const u32 address=(u32)p;
    if (address>=0xb1800000u && address<=0xb5f00000u-bytes) return 1;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        const u32 entry=*(const volatile u32 *)(0xb2b74000u+4u*page)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return 1;
}

static int crop_of(const struct z72_crop_source *source,const u16 image[2])
{
    for (u32 area=1;area<Z72_CROP_COUNT;++area) {
        struct z72_aspect_crop window;
        if (z72_aspect_crop(area,source->width,source->height,&window) &&
            (window.top || window.left) && image[0]==window.width && image[1]==window.height)
            return 1;
    }
    return 0;
}

static int cropped_full_size(const u16 image[2])
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (crop_of(&z72_crop_sources[i],image)) return 1;
    return 0;
}

static u32 refused(const u8 *file)
{
    if (!__atomic_load_n(&ready,__ATOMIC_ACQUIRE)) return ZOOM_LOG_NOT_READY;
    if (!ram(file,0x28)) return ZOOM_LOG_FILE_POINTER;
    if (file[0x24]) return ZOOM_LOG_FLAG;
    const u32 id=*(const u32 *)file;
    if (!id || (id&DCF_TYPE_MASK)>NEF_DCF_TYPE || file[4]>2u) return ZOOM_LOG_FILE_TYPE;
    return ZOOM_LOG_CHECKED;
}

static u8 *playback_photo_size(const u8 *file,struct zoom_log_call *call)
{
    const u32 reason=refused(file);
    zoom_log_why(call,reason);
    if (reason) return 0;
    u8 *size=*(u8 *const *)(file+0xc);
    if (!ram(size,PREVIEW_SIZE+4)) {
        zoom_log_why(call,ZOOM_LOG_SIZE_POINTER);
        return 0;
    }
    if (file[4]!=JPEG_DCF_TYPE || cropped_full_size((const u16 *)(size+IMAGE_SIZE))) return size;
    zoom_log_why(call,ZOOM_LOG_WHOLE_JPEG);
    return 0;
}

static int query_size(const u8 *file,u32 stream,struct zoom_log_call *call,u16 size[2])
{
    u32 (*query)(u32,u32,u32,u16 *)=(void *)0x1055dd59u;
    const u32 index=stream==FULL_PREVIEW ? 0 : stream-SMALL_PREVIEW+1u,bit=1u<<index;
    if (index || !(call->asked&~call->failed&bit)) {
        const u32 error=query(stream,file[4],*(const u32 *)file,size);
        call->asked|=bit;
        call->failed=error ? call->failed|bit : call->failed&~bit;
        call->answers[index]=error ? error : size[0]|((u32)size[1]<<16);
        if (error) zoom_log_why(call,ZOOM_LOG_QUERY_FAILED);
        return !error;
    }
    /* The full JPEG has given its size during this call already. */
    size[0]=(u16)call->answers[0];
    size[1]=(u16)(call->answers[0]>>16);
    return 1;
}

static int preview_size(const u8 *file,u32 stream,struct zoom_log_call *call,u16 size[2])
{
    if (!query_size(file,stream,call,size)) return 0;
    if (stream==FULL_PREVIEW) return cropped_full_size(size);
    return size[0] && size[1] &&
        size[0]<=(stream==SMALL_PREVIEW ? 640u : 1920u) &&
        size[1]<=(stream==SMALL_PREVIEW ? 480u : 1080u);
}

static const struct z72_crop_source *whole_size(u32 width,u32 height)
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (width==z72_crop_sources[i].width && height==z72_crop_sources[i].height) return &z72_crop_sources[i];
    return 0;
}

/* A NEF describes the whole photo, but the full JPEG in it can hold just our
 * crop. Zooming in must not take that JPEG for the whole photo, or old memory
 * shows around the crop. Which request and which decode record it uses, and which
 * sizes stay in memory from an earlier one, is not known. So wherever a size is
 * exactly that of a whole photo, ask the file. JPEG files zoom correctly without
 * this and are left alone. */
static int real_size(const u8 *file,u32 width,u32 height,struct zoom_log_call *call,u16 actual[2])
{
    /* Do not ask again and again for a photo without a crop. Its number can be
     * used for another photo later. */
    static u32 whole_photo,whole_since;
    const struct z72_crop_source *source=file[4]==JPEG_DCF_TYPE ? 0 : whole_size(width,height);
    if (!source) return 0;
    const u32 id=*(const u32 *)file,now=zoom_log_clock();
    if (id!=__atomic_load_n(&whole_photo,__ATOMIC_ACQUIRE) ||
        now-__atomic_load_n(&whole_since,__ATOMIC_RELAXED)>WHOLE_PHOTO_MS) {
        if (!query_size(file,FULL_PREVIEW,call,actual)) return 0;
        if (crop_of(source,actual)) return 1;
        __atomic_store_n(&whole_since,now,__ATOMIC_RELAXED);
        __atomic_store_n(&whole_photo,id,__ATOMIC_RELEASE);
    }
    zoom_log_why(call,ZOOM_LOG_WHOLE_PHOTO);
    return 0;
}

static int real_photo_size(const u8 *file,u8 *size,struct zoom_log_call *call)
{
    u16 actual[2]={0},*image=(u16 *)(size+IMAGE_SIZE);
    if (!real_size(file,image[0],image[1],call,actual)) return 0;
    image[0]=actual[0];
    image[1]=actual[1];
    return 1;
}

static void log_sizes(const u8 *file,u32 sizes[2])
{
    const u8 *size=ram(file,0x28) ? *(const u8 *const *)(file+0xc) : 0;
    const u16 *image=readable(size,PREVIEW_SIZE+4) ? (const u16 *)(size+IMAGE_SIZE) : 0;
    _Static_assert(PREVIEW_SIZE==IMAGE_SIZE+4,"The size of the preview follows");
    sizes[0]=image ? image[0]|((u32)image[1]<<16) : 0;
    sizes[1]=image ? image[2]|((u32)image[3]<<16) : 0;
}

static void log_start(struct zoom_log_call *call,enum zoom_log_hook hook,const u8 *file,u32 caller)
{
    zoom_log_copy((u32 *)call,0,sizeof(*call)/4);
    call->hook=hook;
    call->caller=caller;
    call->file=(u32)file;
    log_sizes(file,call->sizes[0]);
}

static void correct_size(u8 *file,struct zoom_log_call *call)
{
    u8 *size=playback_photo_size(file,call);
    if (!size) return;
    if (real_photo_size(file,size,call)) call->corrected|=ZOOM_LOG_PHOTO;
    const u32 request=*(const u16 *)(file+6);
    if (request>2 || (!request && file[4]==JPEG_DCF_TYPE)) {
        zoom_log_why(call,ZOOM_LOG_REQUEST);
        return;
    }
    /* Playback ordinarily infers previews from a fixed aspect table. */
    u16 actual[2]={0};
    if (preview_size(file,request ? request+3u : FULL_PREVIEW,call,actual)) {
        u16 *expected=(u16 *)(size+(request ? PREVIEW_SIZE : IMAGE_SIZE));
        if (expected[0]!=actual[0] || expected[1]!=actual[1])
            call->corrected|=request ? ZOOM_LOG_PREVIEW : ZOOM_LOG_PHOTO;
        expected[0]=actual[0];
        expected[1]=actual[1];
    }
}

static u32 playback_size(u8 *file)
{
    struct zoom_log_call call;
    log_start(&call,ZOOM_LOG_SIZE,file,(u32)__builtin_return_address(0));
    const u32 result=call.result=native_size(file);
    log_sizes(file,call.sizes[1]);
    correct_size(file,&call);
    log_sizes(file,call.sizes[2]);
    zoom_log_add(&call,ram(file,0x28) ? (const u32 *)file : 0,0);
    return result;
}

/* Notes the real sizes of the records. The log needs the records as they are. */
static void check_records(const u8 *file,u32 (*records)[DECODE_WORDS],struct zoom_log_call *call)
{
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        const u32 stream=(u8)records[i][0];
        u16 actual[2]={0};
        int real;
        if (records[i][1]==1 && (stream==SMALL_PREVIEW || stream==LARGE_PREVIEW ||
            (stream==FULL_PREVIEW && file[4]!=JPEG_DCF_TYPE)))
            real=preview_size(file,stream,call,actual);
        else if (stream==FULL_PREVIEW)
            real=real_size(file,records[i][2],records[i][3],call,actual);
        else {
            /* This can be the RAW picture, which is not cropped. */
            real=0;
            if (file[4]!=JPEG_DCF_TYPE && whole_size(records[i][2],records[i][3]))
                zoom_log_why(call,ZOOM_LOG_OTHER_STREAM);
        }
        if (!real) continue;
        call->real[i]=actual[0]|((u32)actual[1]<<16);
        if (records[i][2]!=actual[0] || records[i][3]!=actual[1]) call->corrected|=ZOOM_LOG_RECORD<<i;
    }
}

static u32 playback_decode(u8 *file)
{
    struct zoom_log_call call;
    log_start(&call,ZOOM_LOG_DECODE,file,(u32)__builtin_return_address(0));
    /* Native code can derive more than the records from the size of the photo. */
    if (!refused(file) && file[4]!=JPEG_DCF_TYPE) {
        u8 *size=*(u8 *const *)(file+0xc);
        if (readable(size,PREVIEW_SIZE+4) && real_photo_size(file,size,&call)) call.corrected|=ZOOM_LOG_BEFORE_NATIVE;
    }
    const u32 result=call.result=native_decode(file);
    log_sizes(file,call.sizes[1]);
    u8 *size=playback_photo_size(file,&call);
    u32 (*records)[DECODE_WORDS]=ram(file,0x28) ? *(u32 (**)[DECODE_WORDS])(file+0x1c) : 0;
    if (size && !ram(records,DECODE_RECORDS*sizeof(*records))) {
        zoom_log_why(&call,ZOOM_LOG_RECORD_POINTER);
        size=0;
    }
    if (size) {
        if (real_photo_size(file,size,&call)) call.corrected|=ZOOM_LOG_PHOTO;
        check_records(file,records,&call);
    }
    log_sizes(file,call.sizes[2]);
    zoom_log_add(&call,ram(file,0x28) ? (const u32 *)file : 0,
                 readable(records,DECODE_RECORDS*sizeof(*records)) ? &records[0][0] : 0);
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        if (!call.real[i]) continue;
        records[i][2]=call.real[i]&0xffffu;
        records[i][3]=call.real[i]>>16;
    }
    return result;
}

int z72_xpan_jpeg_playback_ready(void)
{
    static const struct z72_inline_site size_site={
        .site=0x1055f0b6u,.original=0x47fce92du,.continuation=0x46042500u,.island=0x100ffd38u
    };
    static const struct z72_inline_site decode_site={
        .site=0x10565876u,.original=0x41f0e92du,.continuation=0x4604b086u,.island=0x100ffd40u
    };
    if (__atomic_load_n(&ready,__ATOMIC_ACQUIRE)) return 1;
    if (__atomic_exchange_n(&installing,1,__ATOMIC_ACQUIRE)) return 0;
    if (size_hook==Z72_INLINE_BUSY)
        size_hook=z72_inline_entry_install(&size_site,(u32)playback_size);
    if (size_hook==Z72_INLINE_READY && decode_hook==Z72_INLINE_BUSY)
        decode_hook=z72_inline_entry_install(&decode_site,(u32)playback_decode);
    const int installed=size_hook==Z72_INLINE_READY && decode_hook==Z72_INLINE_READY;
    if (installed) {
        __atomic_store_n(&zoom_log_ready_ms,zoom_log_clock(),__ATOMIC_RELAXED);
        __atomic_store_n(&ready,1,__ATOMIC_RELEASE);
    }
    __atomic_store_n(&installing,0,__ATOMIC_RELEASE);
    return installed;
}
