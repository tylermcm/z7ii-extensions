/* SPDX-License-Identifier: MIT */
#include "inline_call.h"
#include "xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include "playback_zoom_log.h"

enum {
    JPEG_DCF_TYPE=0, NEF_DCF_TYPE=1, DCF_TYPE_MASK=15,
    FULL_PREVIEW=1, SMALL_PREVIEW=4, LARGE_PREVIEW=5,
    IMAGE_SIZE=0x398, PREVIEW_SIZE=0x39c,
    DECODE_RECORDS=6, DECODE_WORDS=6, WHOLE_PHOTO_MS=1000,
    REDUCED=3 /* The smallest decode is an eighth, 1<<3. */
};
_Static_assert(ZOOM_LOG_RECORDS==DECODE_RECORDS && ZOOM_LOG_RECORD_WORDS==DECODE_WORDS,"The log keeps all records");

static u32 installing,ready;
static enum z72_inline_result size_hook,decode_hook;
/* The last cropped photo: where native code keeps its size, that size as native
 * code wrote it, and the real one. */
static struct { u32 photo,view,whole,crop; } last_crop;

/* Only the first argument is known. The others must arrive as they came. */
#define UNUSED __attribute__((unused))
__attribute__((naked)) static u32 native_size(u8 *file UNUSED,u32 b UNUSED,u32 c UNUSED,u32 d UNUSED)
{
    __asm__ volatile("push.w {r2-r8,r9,r10,lr}\n ldr.w pc,1f\n .balign 4\n 1: .word 0x1055f0bb");
}

__attribute__((naked)) static u32 native_decode(u8 *file UNUSED,u32 b UNUSED,u32 c UNUSED,u32 d UNUSED)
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

/* The whole photo that a size describes, in full or reduced by up to 1<<smallest. */
static const struct z72_crop_source *whole_size(u32 width,u32 height,u32 smallest,u32 *shift)
{
    for (*shift=0;*shift<=smallest;++*shift)
        for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
            if (width==(u32)z72_crop_sources[i].width>>*shift && height==(u32)z72_crop_sources[i].height>>*shift)
                return &z72_crop_sources[i];
    return 0;
}

/* A NEF describes the whole photo, but the full JPEG in it can hold just our
 * crop. Zooming in must not take that JPEG for the whole photo, or old memory
 * shows around the crop. Which request and which decode record it uses, and which
 * sizes stay in memory from an earlier one, is not known. So wherever a size is
 * exactly that of a whole photo, or of a decode at a half, a quarter or an eighth
 * of it, ask the file. JPEG files zoom correctly without this and are left alone. */
static int real_size(const u8 *file,u32 width,u32 height,u32 smallest,struct zoom_log_call *call,u16 actual[2])
{
    u32 shift;
    const struct z72_crop_source *source=file[4]==JPEG_DCF_TYPE ? 0 : whole_size(width,height,smallest,&shift);
    if (!source || !query_size(file,FULL_PREVIEW,call,actual)) return 0;
    if (!crop_of(source,actual)) {
        zoom_log_why(call,ZOOM_LOG_WHOLE_PHOTO);
        return 0;
    }
    actual[0]>>=shift; /* All crops can be divided by eight. */
    actual[1]>>=shift;
    return 1;
}

/* After native code. Unless the caller wants to ask, a photo without a crop is not
 * asked for again and again. An answer from before a decode can be outdated. */
static void correct_photo(const u8 *file,u8 *size,int ask,struct zoom_log_call *call)
{
    static u32 whole_photo,whole_since;
    u16 actual[2]={0},*image=(u16 *)(size+IMAGE_SIZE);
    u32 shift;
    const struct z72_crop_source *source=file[4]==JPEG_DCF_TYPE ? 0 : whole_size(image[0],image[1],0,&shift);
    if (!source) return;
    /* A 16:9 photo has the size of a cropped FX photo, so remember which one was
     * asked for. These bits of the number are zero, see refused(). */
    const u32 photo=*(const u32 *)file,now=zoom_log_clock(),whole=image[0]|((u32)image[1]<<16);
    const u32 key=photo|((u32)(source-z72_crop_sources)<<1);
    if (!ask && key==__atomic_load_n(&whole_photo,__ATOMIC_ACQUIRE) &&
        now-__atomic_load_n(&whole_since,__ATOMIC_RELAXED)<=WHOLE_PHOTO_MS) {
        zoom_log_why(call,ZOOM_LOG_WHOLE_PHOTO);
        return;
    }
    __atomic_store_n(&whole_photo,0,__ATOMIC_RELAXED);
    if (real_size(file,image[0],image[1],0,call,actual)) {
        image[0]=actual[0];
        image[1]=actual[1];
        call->corrected|=ZOOM_LOG_PHOTO;
        __atomic_store_n(&last_crop.photo,0,__ATOMIC_RELEASE);
        last_crop.view=(u32)size;
        last_crop.whole=whole;
        last_crop.crop=actual[0]|((u32)actual[1]<<16);
        __atomic_store_n(&last_crop.photo,photo,__ATOMIC_RELEASE);
    } else if (!(call->failed&1u)) {
        __atomic_store_n(&whole_since,now,__ATOMIC_RELAXED);
        __atomic_store_n(&whole_photo,key,__ATOMIC_RELEASE);
    }
}

/* Native code can derive more than the records from the size of the photo. Before
 * it runs, the structure can still belong to another photo and the file may not be
 * loaded, so do not ask. Only put back what we wrote there for this photo. */
static void restore_photo(const u8 *file,struct zoom_log_call *call)
{
    if (refused(file) || file[4]==JPEG_DCF_TYPE) return;
    const u32 size=*(const u32 *)(file+0xc);
    if (*(const u32 *)file!=__atomic_load_n(&last_crop.photo,__ATOMIC_ACQUIRE) || size!=last_crop.view) return;
    u32 *image=(u32 *)(size+IMAGE_SIZE);
    if (*image!=last_crop.whole) return;
    *image=last_crop.crop;
    call->corrected|=ZOOM_LOG_BEFORE_NATIVE;
}

static const u8 *log_sizes(const u8 *file,u32 sizes[2])
{
    const u8 *size=ram(file,0x28) ? *(const u8 *const *)(file+0xc) : 0;
    _Static_assert(PREVIEW_SIZE==IMAGE_SIZE+4,"The size of the preview follows");
    if (!readable(size,PREVIEW_SIZE+4)) return 0;
    zoom_log_copy(sizes,(const u32 *)(size+IMAGE_SIZE),2);
    return size;
}

static void log_start(struct zoom_log_call *call,enum zoom_log_hook hook,const u8 *file,u32 caller)
{
    zoom_log_copy((u32 *)call,0,sizeof(*call)/4);
    call->hook=hook;
    call->caller=caller;
    call->file=(u32)file;
    log_sizes(file,call->sizes[0]);
}

/* Lists where the size structure still describes a whole photo, as two halves of
 * a word or as two words. */
static void find_whole(const u32 *size,u32 whole[ZOOM_LOG_WHOLE])
{
    enum { WORDS=(PREVIEW_SIZE+4)/4 };
    for (u32 i=0,used=0;i<WORDS && used<ZOOM_LOG_WHOLE;++i) {
        u32 shift,form=0;
        if (!size[i]) continue;
        if (whole_size(size[i]&0xffffu,size[i]>>16,REDUCED,&shift)) form=1;
        else if (i+1<WORDS && whole_size(size[i],size[i+1],REDUCED,&shift)) form=2;
        if (form) whole[used++]=(form<<24)|(shift<<16)|(4*i);
    }
}

static void log_end(const u8 *file,const u32 *records,struct zoom_log_call *call)
{
    u32 whole[ZOOM_LOG_WHOLE];
    zoom_log_copy(whole,0,ZOOM_LOG_WHOLE);
    const u8 *size=log_sizes(file,call->sizes[2]);
    if (size) {
        /* Another photo uses this structure now, or this one has another size. */
        if ((u32)size==last_crop.view &&
            (*(const u32 *)file!=last_crop.photo || call->sizes[2][0]!=last_crop.crop))
            __atomic_store_n(&last_crop.photo,0,__ATOMIC_RELEASE);
        find_whole((const u32 *)size,whole);
    }
    zoom_log_add(call,whole,ram(file,0x28) ? (const u32 *)file : 0,records);
}

__attribute__((noinline)) static void correct_size(u8 *file,struct zoom_log_call *call)
{
    u8 *size=playback_photo_size(file,call);
    if (!size) return;
    const u32 request=*(const u16 *)(file+6);
    correct_photo(file,size,!request,call);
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

static u32 playback_size(u8 *file,u32 b,u32 c,u32 d)
{
    struct zoom_log_call call;
    log_start(&call,ZOOM_LOG_SIZE,file,(u32)__builtin_return_address(0));
    const u32 result=call.result=native_size(file,b,c,d);
    log_sizes(file,call.sizes[1]);
    correct_size(file,&call);
    log_end(file,0,&call);
    return result;
}

/* Does this size still describe the whole photo of which the file holds a crop? */
static int whole_left(const u16 photo[2],u32 width,u32 height)
{
    u32 shift;
    const struct z72_crop_source *source=whole_size(width,height,REDUCED,&shift);
    return source && crop_of(source,photo);
}

/* Notes the real sizes of the records. The log needs the records as they are.
 * Not inlined, to leave more of the stack to native code. */
__attribute__((noinline)) static void check_records(const u8 *file,const u16 photo[2],u32 (*records)[DECODE_WORDS],
                                                     struct zoom_log_call *call)
{
    /* Only a photo that we know as cropped can have a reduced record of its crop. */
    const int cropped=cropped_full_size(photo);
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        const u32 stream=(u8)records[i][0];
        u32 width=records[i][2],height=records[i][3];
        u16 actual[2]={0};
        int real=0;
        if (records[i][1]==1 && (stream==SMALL_PREVIEW || stream==LARGE_PREVIEW ||
            (stream==FULL_PREVIEW && file[4]!=JPEG_DCF_TYPE)))
            real=preview_size(file,stream,call,actual);
        else if (stream==FULL_PREVIEW)
            real=real_size(file,width,height,cropped ? REDUCED : 0,call,actual);
        if (real) {
            if (width!=actual[0] || height!=actual[1]) call->corrected|=ZOOM_LOG_RECORD<<i;
            width=actual[0];
            height=actual[1];
            call->real[i]=width|(height<<16);
        }
        if (file[4]==JPEG_DCF_TYPE) continue;
        /* Another stream can be the RAW picture, which is not cropped. Leave it
         * alone, but note both sizes: native code may have taken it from ours. */
        if (whole_left(photo,width,height) || whole_left(photo,records[i][4],records[i][5]))
            zoom_log_why(call,stream==FULL_PREVIEW ? ZOOM_LOG_SIZE_LEFT : ZOOM_LOG_OTHER_STREAM);
        else if (stream!=FULL_PREVIEW && cropped && width==photo[0] && height==photo[1])
            zoom_log_why(call,ZOOM_LOG_OTHER_CROP);
    }
}

static u32 playback_decode(u8 *file,u32 b,u32 c,u32 d)
{
    struct zoom_log_call call;
    log_start(&call,ZOOM_LOG_DECODE,file,(u32)__builtin_return_address(0));
    restore_photo(file,&call);
    const u32 result=call.result=native_decode(file,b,c,d);
    log_sizes(file,call.sizes[1]);
    u8 *size=playback_photo_size(file,&call);
    u32 (*records)[DECODE_WORDS]=ram(file,0x28) ? *(u32 (**)[DECODE_WORDS])(file+0x1c) : 0;
    if (size && !ram(records,DECODE_RECORDS*sizeof(*records))) {
        zoom_log_why(&call,ZOOM_LOG_RECORD_POINTER);
        size=0;
    }
    if (size) {
        correct_photo(file,size,1,&call);
        check_records(file,(const u16 *)(size+IMAGE_SIZE),records,&call);
    }
    log_end(file,readable(records,DECODE_RECORDS*sizeof(*records)) ? &records[0][0] : 0,&call);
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
