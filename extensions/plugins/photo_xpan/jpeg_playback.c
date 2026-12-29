/* SPDX-License-Identifier: MIT */
#include "inline_call.h"
#include "playback.h"
#include "xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include "playback_zoom_log.h"

enum {
    JPEG_DCF_TYPE=0, NEF_DCF_TYPE=1, DCF_TYPE_MASK=15,
    /* Stream 1 is the photo itself: the JPEG, or in a NEF the RAW picture with its
     * border, 8288 x 5520. A camera log shows the full JPEG of a NEF as stream 6. */
    MAIN_PICTURE=1, SMALL_PREVIEW=4, LARGE_PREVIEW=5, NEF_FULL_JPEG=6,
    IMAGE_SIZE=0x398, PREVIEW_SIZE=0x39c,
    DECODE_RECORDS=6, DECODE_WORDS=6, KNOWN_CROPS=8, READ_TRIES=3,
    CROP_WAITING=1 /* Instead of a crop: the camera could not read the file yet. */
};
_Static_assert(ZOOM_LOG_RECORDS==DECODE_RECORDS && ZOOM_LOG_RECORD_WORDS==DECODE_WORDS,"The log keeps all records");

static u32 installing,ready;
static enum z72_inline_result size_hook,decode_hook,shot_size_hook,saved_size_hook,draw_hook;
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

static const struct z72_crop_source *whole_photo(u32 width,u32 height)
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (width==z72_crop_sources[i].width && height==z72_crop_sources[i].height) return &z72_crop_sources[i];
    return 0;
}

/* Is this the size of one of our crops of the photo? */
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

/* Does this size describe the whole photo of which "full" is one of our crops? */
static int whole_of(u32 width,u32 height,const u16 full[2])
{
    const struct z72_crop_source *source=whole_photo(width,height);
    return source && crop_of(source,full);
}

static int cropped_full_size(const u16 image[2])
{
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i)
        if (crop_of(&z72_crop_sources[i],image)) return 1;
    return 0;
}

static int review_full_aspect(u32 width,u32 height,const struct z72_crop_source *full)
{
    if (width<320u || height<216u || width>4096u || height>4096u) return 0;
    const int difference=(int)(width*full->height)-(int)(height*full->width);
    return difference>=-6*full->width && difference<=6*full->width;
}

static int jpeg_file(u32 file) { return file && (file&DCF_TYPE_MASK)==JPEG_DCF_TYPE; }

enum { SHOT_CROPS=16 };
static u32 shot_crops[SHOT_CROPS];

static u32 *shot_crop_slot(u32 file) { return &shot_crops[(file>>5)&(SHOT_CROPS-1u)]; }

static void commit_photo_info(u32 entry)
{
    ((void (*)(u32))0x105294b5u)(entry);
}

/* The physical DCF entry is populated from shooting settings before the shot
 * is written. Immediate playback reads this entry for both the overlay and
 * decoder geometry. Use the same active crop as the preview encoder. */
__attribute__((used,noinline)) static void publish_shot_jpeg_size(u32 entry,u32 file,u32 *info)
{
    struct z72_aspect_crop crop;
    const u32 size=info[3];
    if (jpeg_file(file)) {
        const u32 area=z72_xpan_capture_area(),height=size>>16;
        u32 key=0;
        if (z72_aspect_crop(area,size&0xffffu,height,&crop) && (crop.left || crop.top)) {
            info[3]=crop.width|((u32)crop.height<<16);
            /* The key has room for a Viewfinder area only. A preview with the crop of the
             * teleconverter has the stock aspect, so the review could not tell it from
             * the full raster and would crop it twice. */
            if (!z72_crop_is_teleconverter(area))
                key=file|area|(height==z72_crop_sources[Z72_SOURCE_WIDE].height ? 8u : 0u);
        }
        __atomic_store_n(shot_crop_slot(file),key,__ATOMIC_RELEASE);
    }
    commit_photo_info(entry);
}

__attribute__((naked)) static void shot_jpeg_size_entry(void)
{
    __asm__ volatile("mov r1,sl\n ldr r2,[sp,#4]\n b.w publish_shot_jpeg_size");
}

/* The file task later republishes dimensions from the uncropped input.
 * At that point the encoded main JPEG supplies the actual dimensions. */
__attribute__((used,noinline)) static void publish_saved_jpeg_size(u32 entry,const u32 *request,u32 *info)
{
    if (ram(request,0x10) && jpeg_file(request[0])) {
        const u32 *parts=(const u32 *)request[3];
        if (ram(parts,0x2c)) {
            const u16 *jpeg=(const u16 *)parts[0x28/4];
            const u32 size=info[3];
            if (ram(jpeg,0x10) && ((const u32 *)jpeg)[3]) {
                if (whole_of(size&0xffffu,size>>16,jpeg+1))
                    info[3]=jpeg[1]|((u32)jpeg[2]<<16);
                else if (whole_photo(jpeg[1],jpeg[2]))
                    __atomic_store_n(shot_crop_slot(request[0]),0,__ATOMIC_RELEASE);
            }
        }
    }
    commit_photo_info(entry);
}

__attribute__((naked)) static void saved_jpeg_size_entry(void)
{
    __asm__ volatile("mov r1,r5\n mov r2,r8\n b.w publish_saved_jpeg_size");
}

__attribute__((naked)) static void native_review_draw(const u32 *view UNUSED,const u32 *image UNUSED)
{
    __asm__ volatile("push {r4-r7,lr}\n sub sp,#0x44\n ldr.w pc,1f\n .balign 4\n 1: .word 0x1055e501");
}

/* The immediate review can still offer the full FX raster from the capture
 * pipeline. Its source and destination rectangles both have the stock aspect.
 * Clip that raster centrally using the crop recorded for this DCF entry. A
 * later file-backed preview already has its own aspect and passes through. */
static __attribute__((target("hwdiv"))) void draw_review_jpeg(const u32 *view,const u32 *image)
{
    if (!ram(view,0x30) || !ram(image,0x38) || !jpeg_file(view[0])) goto stock;
    const u32 key=__atomic_load_n(shot_crop_slot(view[0]),__ATOMIC_ACQUIRE);
    if ((key&~DCF_TYPE_MASK)!=view[0]) goto stock;
    const struct z72_crop_source *full=&z72_crop_sources[key&8u ? Z72_SOURCE_WIDE : Z72_SOURCE_FX];
    struct z72_aspect_crop crop;
    if (!z72_aspect_crop(key&7u,full->width,full->height,&crop)) goto stock;

    const u16 *geometry=(const u16 *)view,*surface=(const u16 *)image;
    const u32 rotation=geometry[0x28/2],mode=geometry[0xc/2];
    const u32 width=surface[0x32/2],height=surface[0x34/2];
    const u32 dest_w=geometry[0x22/2],dest_h=geometry[0x24/2];
    const u32 x=surface[0x28/2],y=surface[0x2a/2];
    if (rotation>3u || (mode!=0u && mode!=2u && mode!=3u) ||
        x+width>surface[0x2e/2] || y+height>surface[0x30/2] ||
        !review_full_aspect(width,height,full) ||
        !review_full_aspect(rotation&1u ? dest_h : dest_w,rotation&1u ? dest_w : dest_h,full))
        goto stock;

    union { u32 words[0x38/4]; u16 half[0x38/2]; } image_copy;
    union { u32 words[0x30/4]; u16 half[0x30/2]; } view_copy;
    for (u32 i=0;i<0x38/4;++i) image_copy.words[i]=image[i];
    for (u32 i=0;i<0x30/4;++i) view_copy.words[i]=view[i];
    u16 *src=image_copy.half,*dst=view_copy.half;
    /* Match the four-pixel width and eight-row height alignment of the
     * embedded preview encoder. Keep the chroma origin aligned as well. */
    const u32 cropped_w=((width*crop.width+full->width/2u)/full->width)&~3u;
    const u32 cropped_h=((height*crop.height+full->height/2u)/full->height)&~7u;
    const u32 left=((width-cropped_w)/2u)&~1u;
    const u32 top=((height-cropped_h)/2u)&~1u;
    src[0x28/2]=x+left;
    src[0x2a/2]=y+top;
    src[0x32/2]=cropped_w;
    src[0x34/2]=cropped_h;

    const u32 ratio_w=rotation&1u ? crop.height : crop.width;
    const u32 ratio_h=rotation&1u ? crop.width : crop.height;
    u32 fitted_w=dest_w,fitted_h=dest_h;
    if (dest_w*ratio_h>dest_h*ratio_w) fitted_w=(dest_h*ratio_w/ratio_h)&~1u;
    else fitted_h=(dest_w*ratio_h/ratio_w)&~1u;
    const u32 left_margin=((dest_w-fitted_w)/2u)&~1u;
    const u32 top_margin=((dest_h-fitted_h)/2u)&~1u;
    dst[0x18/2]+=left_margin;
    dst[0x1a/2]+=top_margin;
    dst[0x22/2]=dest_w-2u*left_margin;
    dst[0x24/2]=dest_h-2u*top_margin;
    native_review_draw(view_copy.words,image_copy.words);
    return;
stock:
    native_review_draw(view,image);
}

/* For a photo taken since power-on, the camera remembers the size of the whole
 * photo. Native decode takes it from there every time, and zooming in then looks for
 * the picture in the wrong place. Read from the card, the size is the real one. So the
 * metadata hook of Open Gate has a photo noted here read again. A log showed that it
 * does not help to write the size into the metadata: the camera restores the old one. */
static struct { u32 file,crop,tries,reads; } known_crops[KNOWN_CROPS];
static u32 known_busy,known_next;

static u32 known_slot(u32 file)
{
    u32 slot=0;
    while (slot<KNOWN_CROPS && __atomic_load_n(&known_crops[slot].file,__ATOMIC_ACQUIRE)!=file) ++slot;
    return slot;
}

/* The size of the full JPEG, zero for a photo that is not cropped, or CROP_WAITING. */
static void note_crop(u32 file,u32 crop)
{
    u32 slot=known_slot(file);
    if ((slot<KNOWN_CROPS ? known_crops[slot].crop : 0)==crop ||
        __atomic_exchange_n(&known_busy,1,__ATOMIC_ACQUIRE)) return;
    if (slot==KNOWN_CROPS) {
        slot=known_next;
        known_next=(known_next+1u)%KNOWN_CROPS;
    }
    __atomic_store_n(&known_crops[slot].file,0,__ATOMIC_SEQ_CST);
    known_crops[slot].crop=crop;
    known_crops[slot].tries=known_crops[slot].reads=0;
    if (crop) __atomic_store_n(&known_crops[slot].file,file,__ATOMIC_RELEASE);
    __atomic_store_n(&known_busy,0,__ATOMIC_RELEASE);
}

/* Playback asks for the metadata of a file, and the camera has it in memory. Must it be
 * read from the card again? If that does not help, only a few times. */
int z72_xpan_stale_metadata(u32 file,const u32 *info)
{
    const u32 slot=file ? known_slot(file) : KNOWN_CROPS;
    /* Before the size query can read a file, neither can the camera, and it would keep the error. */
    if (slot==KNOWN_CROPS || known_crops[slot].crop==CROP_WAITING) return 0;
    const u32 size=info[3];
    const u16 full[2]={(u16)known_crops[slot].crop,(u16)(known_crops[slot].crop>>16)};
    /* No size: the camera could not read the file the last time. */
    const int stale=!size || whole_of(size&0xffffu,size>>16,full);
    zoom_log_metadata_start(file,info,stale);
    if (!stale) known_crops[slot].tries=0;
    if (!stale || known_crops[slot].tries>=READ_TRIES) return 0;
    ++known_crops[slot].tries;
    ++known_crops[slot].reads;
    return 1;
}

static void log_known_crops(struct z72_diagnostic_log *log)
{
    for (u32 i=0;i<KNOWN_CROPS;++i)
        if (known_crops[i].file) zoom_log_line(log,"known",&known_crops[i].file,sizeof(*known_crops)/4);
}

static struct zoom_log_wait { u32 file,failed_ms,caller,asked_ms,answer; } waits[ZOOM_LOG_WAITS];

static void log_wait(u32 file,u32 caller,u32 now,u32 answer)
{
    static u32 next;
    u32 i=0;
    while (i<ZOOM_LOG_WAITS && waits[i].file!=file) ++i;
    if (i==ZOOM_LOG_WAITS) {
        i=next;
        next=(next+1u)%ZOOM_LOG_WAITS;
        waits[i]=(struct zoom_log_wait){.file=file};
    }
    if (!caller) waits[i].failed_ms=zoom_log_clock();
    else {
        waits[i].caller=caller;
        waits[i].asked_ms=now;
        waits[i].answer=answer;
    }
}

static void log_waits(struct z72_diagnostic_log *log)
{
    for (u32 i=0;i<ZOOM_LOG_WAITS;++i)
        if (waits[i].file) zoom_log_line(log,"waited",&waits[i].file,sizeof(*waits)/4);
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

static u32 full_stream(const u8 *file) { return file[4]==NEF_DCF_TYPE ? NEF_FULL_JPEG : MAIN_PICTURE; }

static u32 size_query(u32 stream,u32 type,u32 file,u16 size[2])
{
    return ((u32 (*)(u32,u32,u32,u16 *))0x1055dd59u)(stream,type,file,size);
}

static int query_size(const u8 *file,u32 stream,struct zoom_log_call *call,u16 size[2])
{
    const u32 index=stream==SMALL_PREVIEW ? 1u : stream==LARGE_PREVIEW ? 2u : 0;
    const u32 error=size_query(stream,file[4],*(const u32 *)file,size);
    call->asked|=1u<<index;
    call->answers[index]=error ? error : size[0]|((u32)size[1]<<16);
    if (!error) return 1;
    call->failed|=1u<<index;
    zoom_log_why(call,ZOOM_LOG_QUERY_FAILED);
    return 0;
}

static int preview_size(const u8 *file,u32 stream,struct zoom_log_call *call,u16 size[2])
{
    if (!query_size(file,stream,call,size)) return 0;
    if (stream==full_stream(file)) return cropped_full_size(size);
    return size[0] && size[1] &&
        size[0]<=(stream==SMALL_PREVIEW ? 640u : 1920u) &&
        size[1]<=(stream==SMALL_PREVIEW ? 480u : 1080u);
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
        if (whole_photo(size[i]&0xffffu,size[i]>>16)) whole[used++]=(1u<<24)|(4*i);
        else if (i+1<WORDS && whole_photo(size[i],size[i+1])) whole[used++]=(2u<<24)|(4*i);
    }
}

static void log_end(const u8 *file,const u32 *records,struct zoom_log_call *call)
{
    u32 whole[ZOOM_LOG_WHOLE];
    zoom_log_copy(whole,0,ZOOM_LOG_WHOLE);
    const u8 *size=log_sizes(file,call->sizes[2]);
    if (size) find_whole((const u32 *)size,whole);
    zoom_log_add(call,whole,ram(file,0x28) ? (const u32 *)file : 0,records);
}

__attribute__((noinline)) static void correct_size(u8 *file,struct zoom_log_call *call)
{
    u8 *size=playback_photo_size(file,call);
    if (!size) return;
    const u32 request=*(const u16 *)(file+6);
    if (request>2 || (!request && file[4]==JPEG_DCF_TYPE)) {
        zoom_log_why(call,ZOOM_LOG_REQUEST);
        return;
    }
    /* Playback ordinarily infers previews from a fixed aspect table. */
    u16 actual[2]={0};
    if (preview_size(file,request ? request+3u : full_stream(file),call,actual)) {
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

/* A NEF describes the whole photo, but the full JPEG in it holds just our crop.
 * Zooming in shows that JPEG. With the size of the whole photo, old memory shows
 * around the crop, on the whole screen or in the overview map. JPEG files have
 * the right size already.
 * The records get their real sizes later: the log needs them as they are.
 * Not inlined, to leave more of the stack to native code. */
__attribute__((noinline)) static void correct_decode(const u8 *file,u16 *image,u32 (*records)[DECODE_WORDS],
                                                      struct zoom_log_call *call)
{
    const int nef=file[4]==NEF_DCF_TYPE;
    int whole=nef && whole_photo(image[0],image[1]);
    for (u32 i=0;nef && i<DECODE_RECORDS;++i)
        whole|=(u8)records[i][0]==NEF_FULL_JPEG && whole_photo(records[i][2],records[i][3]);
    u16 full[2]={0};
    if (whole && !query_size(file,NEF_FULL_JPEG,call,full)) {
        /* Right after the shot the file is still being written. A crop known for this
         * number can be that of a deleted photo. */
        note_crop(*(const u32 *)file,CROP_WAITING);
        log_wait(*(const u32 *)file,0,0,0);
    } else if (whole) {
        const int cropped=cropped_full_size(full);
        note_crop(*(const u32 *)file,cropped ? full[0]|((u32)full[1]<<16) : 0);
        if (!cropped) zoom_log_why(call,ZOOM_LOG_WHOLE_PHOTO);
        else if (whole_of(image[0],image[1],full)) {
            image[0]=full[0];
            image[1]=full[1];
            call->corrected|=ZOOM_LOG_PHOTO;
        }
    }
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        const u32 stream=(u8)records[i][0];
        u16 actual[2]={full[0],full[1]};
        int real=0;
        if (records[i][1]==1 && (stream==SMALL_PREVIEW || stream==LARGE_PREVIEW ||
            (stream==MAIN_PICTURE && !nef && file[4]!=JPEG_DCF_TYPE))) {
            real=preview_size(file,stream,call,actual);
        } else if (whole_of(records[i][2],records[i][3],full)) {
            real=stream==NEF_FULL_JPEG;
            if (!real) zoom_log_why(call,ZOOM_LOG_OTHER_STREAM);
        }
        if (!real) continue;
        call->real[i]=actual[0]|((u32)actual[1]<<16);
        if (records[i][2]!=actual[0] || records[i][3]!=actual[1]) call->corrected|=ZOOM_LOG_RECORD<<i;
    }
}

static u32 playback_decode(u8 *file,u32 b,u32 c,u32 d)
{
    struct zoom_log_call call;
    log_start(&call,ZOOM_LOG_DECODE,file,(u32)__builtin_return_address(0));
    const u32 result=call.result=native_decode(file,b,c,d);
    log_sizes(file,call.sizes[1]);
    u8 *size=playback_photo_size(file,&call);
    u32 (*records)[DECODE_WORDS]=ram(file,0x28) ? *(u32 (**)[DECODE_WORDS])(file+0x1c) : 0;
    if (size && !ram(records,DECODE_RECORDS*sizeof(*records))) {
        zoom_log_why(&call,ZOOM_LOG_RECORD_POINTER);
        size=0;
    }
    if (size) correct_decode(file,(u16 *)(size+IMAGE_SIZE),records,&call);
    log_end(file,readable(records,DECODE_RECORDS*sizeof(*records)) ? &records[0][0] : 0,&call);
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        if (!call.real[i]) continue;
        records[i][2]=call.real[i]&0xffffu;
        records[i][3]=call.real[i]>>16;
    }
    return result;
}

enum { OPEN_CALL=0x1066dcecu, REOPEN_CALL=0x1066e2f6u, ZOOM_CALL=0x10672b00u, METADATA=0x1060bf2bu };

/* Playback is about to ask for the metadata of a photo. If the camera could not read
 * the file at the last decode, it may now: look for a crop before the zoom, not after
 * it. When a photo is opened, also check the crop known for its number. Not in the
 * metadata hook, because the camera's locks there are not known. */
__attribute__((used,noinline)) static void before_metadata(u32 file,u32 caller)
{
    const u32 slot=file ? known_slot(file) : KNOWN_CROPS;
    if (!__atomic_load_n(&ready,__ATOMIC_ACQUIRE) || slot==KNOWN_CROPS) return;
    const int zoom=caller==ZOOM_CALL+5u || caller==z72_playback_translate(ZOOM_CALL+5u);
    if (zoom && known_crops[slot].crop!=CROP_WAITING) return;
    u16 full[2]={0};
    const u32 error=size_query(NEF_FULL_JPEG,NEF_DCF_TYPE,file,full);
    const u32 size=full[0]|((u32)full[1]<<16);
    log_wait(file,caller,zoom_log_clock(),error ? error : size);
    note_crop(file,error ? (u32)CROP_WAITING : cropped_full_size(full) ? size : 0);
}

/* Registers and LR go on as they came: the metadata hook knows playback by LR. */
__attribute__((naked)) static void photo_metadata(void)
{
    __asm__ volatile("push.w {r0-r3,r12,lr}\n mov r1, lr\n bl before_metadata\n pop.w {r0-r3,r12,lr}\n"
                     " ldr.w pc,1f\n .balign 4\n 1: .word 0x1060bf2b");
}

static u32 playback_target(u32 site,u32 target)
{
    return target==METADATA && (site==OPEN_CALL || site==REOPEN_CALL || site==ZOOM_CALL) ? (u32)photo_metadata : target;
}

static int playback_configure(void) { return 1; }
__attribute__((visibility("hidden"))) const struct z72_playback_client z72_xpan_playback_client={
    playback_target,playback_configure
};

int z72_xpan_jpeg_playback_ready(void)
{
    static const struct z72_inline_site size_site={
        .site=0x1055f0b6u,.original=0x47fce92du,.continuation=0x46042500u,.island=0x100ffd38u
    };
    static const struct z72_inline_site decode_site={
        .site=0x10565876u,.original=0x41f0e92du,.continuation=0x4604b086u,.island=0x100ffd40u
    };
    static const struct z72_inline_site shot_size_site={
        .site=0x104efcf6u,.original=0xfbddf039u,.continuation=0xf0774630u,.island=0x100ffed0u
    },saved_size_site={
        .site=0x104efdc4u,.original=0xfb76f039u,.continuation=0xf0774638u,.island=0x100ffed8u
    },draw_site={
        .site=0x1055e4fcu,.original=0xb091b5f0u,.continuation=0xe01f04fu,.island=0x100ffee0u
    };
    if (__atomic_load_n(&ready,__ATOMIC_ACQUIRE)) return 1;
    if (__atomic_exchange_n(&installing,1,__ATOMIC_ACQUIRE)) return 0;
    if (size_hook==Z72_INLINE_BUSY)
        size_hook=z72_inline_entry_install(&size_site,(u32)playback_size);
    if (size_hook==Z72_INLINE_READY && decode_hook==Z72_INLINE_BUSY)
        decode_hook=z72_inline_entry_install(&decode_site,(u32)playback_decode);
    if (decode_hook==Z72_INLINE_READY && shot_size_hook==Z72_INLINE_BUSY)
        shot_size_hook=z72_inline_call_install(&shot_size_site,(u32)shot_jpeg_size_entry);
    if (shot_size_hook==Z72_INLINE_READY && saved_size_hook==Z72_INLINE_BUSY)
        saved_size_hook=z72_inline_call_install(&saved_size_site,(u32)saved_jpeg_size_entry);
    if (saved_size_hook==Z72_INLINE_READY && draw_hook==Z72_INLINE_BUSY)
        draw_hook=z72_inline_replace_install(&draw_site,(u32)draw_review_jpeg);
    const int installed=size_hook==Z72_INLINE_READY && decode_hook==Z72_INLINE_READY &&
        shot_size_hook==Z72_INLINE_READY && saved_size_hook==Z72_INLINE_READY && draw_hook==Z72_INLINE_READY;
    if (installed) {
        __atomic_store_n(&zoom_log_ready_ms,zoom_log_clock(),__ATOMIC_RELAXED);
        __atomic_store_n(&ready,1,__ATOMIC_RELEASE);
    }
    __atomic_store_n(&installing,0,__ATOMIC_RELEASE);
    return installed;
}
