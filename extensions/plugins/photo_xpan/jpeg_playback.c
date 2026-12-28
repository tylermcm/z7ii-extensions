/* SPDX-License-Identifier: MIT */
#include "inline_call.h"
#include "xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
typedef unsigned char u8;

enum {
    JPEG_DCF_TYPE=0, NEF_DCF_TYPE=1, DCF_TYPE_MASK=15,
    /* Stream 1 is the photo itself: the JPEG, or in a NEF the RAW picture with its
     * border, 8288 x 5520. A camera log shows the full JPEG of a NEF as stream 6. */
    MAIN_PICTURE=1, SMALL_PREVIEW=4, LARGE_PREVIEW=5, NEF_FULL_JPEG=6,
    IMAGE_SIZE=0x398, PREVIEW_SIZE=0x39c,
    DECODE_RECORDS=6, DECODE_WORDS=6, KNOWN_CROPS=8, READ_TRIES=3
};

static u32 installing,ready;
static enum z72_inline_result size_hook,decode_hook;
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

/* For a photo taken since power-on, the camera remembers the size of the whole
 * photo. Native decode takes it from there every time, and zooming in then looks for
 * the picture in the wrong place. Read from the card, the size is the real one. So the
 * metadata hook of Open Gate has a photo noted here read again. A log showed that it
 * does not help to write the size into the metadata: the camera restores the old one. */
static struct { u32 file,crop,tries; } known_crops[KNOWN_CROPS];
static u32 known_busy,known_next;

static u32 known_slot(u32 file)
{
    u32 slot=0;
    while (slot<KNOWN_CROPS && __atomic_load_n(&known_crops[slot].file,__ATOMIC_ACQUIRE)!=file) ++slot;
    return slot;
}

/* After a decode, when the full JPEG could be read. Zero for a photo that is not cropped. */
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
    known_crops[slot].tries=0;
    if (crop) __atomic_store_n(&known_crops[slot].file,file,__ATOMIC_RELEASE);
    __atomic_store_n(&known_busy,0,__ATOMIC_RELEASE);
}

/* Playback asks for the metadata of a file, and the camera has it in memory. Must it be
 * read from the card again? If that does not help, only a few times. */
int z72_xpan_stale_metadata(u32 file,const u32 *info)
{
    const u32 slot=file ? known_slot(file) : KNOWN_CROPS;
    if (slot==KNOWN_CROPS) return 0;
    const u32 size=info[3];
    const u16 full[2]={(u16)known_crops[slot].crop,(u16)(known_crops[slot].crop>>16)};
    /* No size: the camera could not read the file the last time. */
    const int stale=!size || whole_of(size&0xffffu,size>>16,full);
    if (!stale) known_crops[slot].tries=0;
    if (!stale || known_crops[slot].tries>=READ_TRIES) return 0;
    ++known_crops[slot].tries;
    return 1;
}

static u8 *playback_photo_size(const u8 *file)
{
    if (!__atomic_load_n(&ready,__ATOMIC_ACQUIRE) || !ram(file,0x28) || file[0x24]) return 0;
    const u32 id=*(const u32 *)file;
    if (!id || (id&DCF_TYPE_MASK)>NEF_DCF_TYPE || file[4]>2u) return 0;
    u8 *size=*(u8 *const *)(file+0xc);
    if (!ram(size,PREVIEW_SIZE+4)) return 0;
    if (file[4]!=JPEG_DCF_TYPE || cropped_full_size((const u16 *)(size+IMAGE_SIZE))) return size;
    return 0;
}

static u32 full_stream(const u8 *file) { return file[4]==NEF_DCF_TYPE ? NEF_FULL_JPEG : MAIN_PICTURE; }

static int query_size(const u8 *file,u32 stream,u16 size[2])
{
    u32 (*query)(u32,u32,u32,u16 *)=(void *)0x1055dd59u;
    return !query(stream,file[4],*(const u32 *)file,size);
}

static int preview_size(const u8 *file,u32 stream,u16 size[2])
{
    if (!query_size(file,stream,size)) return 0;
    if (stream==full_stream(file)) return cropped_full_size(size);
    return size[0] && size[1] &&
        size[0]<=(stream==SMALL_PREVIEW ? 640u : 1920u) &&
        size[1]<=(stream==SMALL_PREVIEW ? 480u : 1080u);
}

static u32 playback_size(u8 *file,u32 b,u32 c,u32 d)
{
    const u32 result=native_size(file,b,c,d);
    u8 *size=playback_photo_size(file);
    if (!size) return result;
    const u32 request=*(const u16 *)(file+6);
    if (request>2 || (!request && file[4]==JPEG_DCF_TYPE)) return result;
    /* Playback ordinarily infers previews from a fixed aspect table. */
    u16 actual[2]={0};
    if (preview_size(file,request ? request+3u : full_stream(file),actual)) {
        u16 *expected=(u16 *)(size+(request ? PREVIEW_SIZE : IMAGE_SIZE));
        expected[0]=actual[0];
        expected[1]=actual[1];
    }
    return result;
}

/* A NEF describes the whole photo, but the full JPEG in it holds just our crop.
 * Zooming in shows that JPEG. With the size of the whole photo, old memory shows
 * around the crop, on the whole screen or in the overview map. JPEG files have
 * the right size already.
 * Not inlined, to leave more of the stack to native code. */
__attribute__((noinline)) static void correct_decode(const u8 *file)
{
    u8 *size=playback_photo_size(file);
    if (!size) return;
    u32 (*records)[DECODE_WORDS]=*(u32 (*const *)[DECODE_WORDS])(file+0x1c);
    if (!ram(records,DECODE_RECORDS*sizeof(*records))) return;
    u16 *image=(u16 *)(size+IMAGE_SIZE);
    const int nef=file[4]==NEF_DCF_TYPE;
    int whole=nef && whole_photo(image[0],image[1]);
    for (u32 i=0;nef && i<DECODE_RECORDS;++i)
        whole|=(u8)records[i][0]==NEF_FULL_JPEG && whole_photo(records[i][2],records[i][3]);
    u16 full[2]={0};
    if (whole && query_size(file,NEF_FULL_JPEG,full)) {
        const int cropped=cropped_full_size(full);
        note_crop(*(const u32 *)file,cropped ? full[0]|((u32)full[1]<<16) : 0);
        if (cropped && whole_of(image[0],image[1],full)) {
            image[0]=full[0];
            image[1]=full[1];
        }
    }
    for (u32 i=0;i<DECODE_RECORDS;++i) {
        const u32 stream=(u8)records[i][0];
        u16 actual[2]={full[0],full[1]};
        int real;
        if (records[i][1]==1 && (stream==SMALL_PREVIEW || stream==LARGE_PREVIEW ||
            (stream==MAIN_PICTURE && !nef && file[4]!=JPEG_DCF_TYPE)))
            real=preview_size(file,stream,actual);
        else real=stream==NEF_FULL_JPEG && whole_of(records[i][2],records[i][3],full);
        if (!real) continue;
        records[i][2]=actual[0];
        records[i][3]=actual[1];
    }
}

static u32 playback_decode(u8 *file,u32 b,u32 c,u32 d)
{
    const u32 result=native_decode(file,b,c,d);
    correct_decode(file);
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
    if (installed) __atomic_store_n(&ready,1,__ATOMIC_RELEASE);
    __atomic_store_n(&installing,0,__ATOMIC_RELEASE);
    return installed;
}
