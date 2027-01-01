/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "inline_call.h"
#include "open_gate_playback_preview.h"
#include "playback.h"
#include "services.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(const volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))

enum {
    VIDEO=0xb1f4c524u, VIDEO_FRAME_POOL=0xb1f4b790u+2u*0xacu,
    STOCK_4K_FRAME_BYTES=0x00bdd800u, STOCK_4K_LUMA_BYTES=3840u*2160u,
    OG_CODED_WIDTH=2080u, OG_CODED_HEIGHT=1392u, OG_LUMA_BYTES=OG_CODED_WIDTH*OG_CODED_HEIGHT,
    NIKON_METADATA_BUFFER=0xb28f3dd0u,
    /* Value offsets within the Nikon NCTG of playback_preview.udta. */
    PREVIEW_FRAMES=140u, PREVIEW_CAPTURE_RATE=156u, PREVIEW_PLAYBACK_RATE=172u,
    PREVIEW_WIDTH=208u, PREVIEW_HEIGHT=218u,
    PREVIEW_AUDIO_FORMAT=238u, PREVIEW_AUDIO_CHANNELS=248u,
    PREVIEW_AUDIO_BITS=258u, PREVIEW_AUDIO_RATE=268u,
    RETRY_CAPACITY=8u,
};

static u32 playback_installed, og_context, og_decoder_ready;
static int og_decoder_initializing;
static u32 retry_lock, retried_files[RETRY_CAPACITY], retry_count, retry_next;

static int playback_ready(void) { return __atomic_load_n(&playback_installed,__ATOMIC_ACQUIRE)!=0; }

/* Limit revalidation of cached, dimensionless movie entries. */
static int retry_cached_file(u32 file)
{
    if (__atomic_exchange_n(&retry_lock,1,__ATOMIC_ACQUIRE)) return 0;
    int retry=1;
    for (u32 i=0;i<retry_count;++i)
        if (retried_files[i]==file) retry=0;
    if (retry) {
        retried_files[retry_next]=file;
        retry_next=(retry_next+1u)%RETRY_CAPACITY;
        if (retry_count<RETRY_CAPACITY) ++retry_count;
    }
    __atomic_store_n(&retry_lock,0,__ATOMIC_RELEASE);
    return retry;
}

/* Playback opens a photo, or zooms in. While our copy of the playback code runs, its
 * calls come from other addresses. */
static int photo_caller(u32 caller)
{
    static const u32 callers[]={0x1066dcf1u,0x1066e2fbu,0x10672b05u};
    for (u32 i=0;i<sizeof(callers)/sizeof(*callers);++i)
        if (caller==callers[i] || caller==z72_playback_translate(callers[i])) return 1;
    return 0;
}

static void log_metadata(u32 caller,u32 file,u32 cached,u32 size)
{
    if (z72_services->photo_metadata) z72_services->photo_metadata(caller,file,cached,size);
}

__attribute__((used,noinline)) static u32 metadata_cached(u32 entry,u32 file,u32 caller)
{
    const u32 cached=CALL(0x10567fb9u,u32,u32)(entry);
    /* Single-file preview, its alternate entry, and the thumbnail request. */
    const int preview=caller==0x1066e2fbu || caller==0x1066dcf1u || caller==0x1055f1a3u,photo=photo_caller(caller);
    if (cached!=1u || !playback_ready() || (!preview && !photo)) {
        log_metadata(caller,file,cached,0);
        return cached;
    }
    const u32 info=CALL(0x105294b1u,u32,u32)(entry),size=WORD(info+0xcu);
    log_metadata(caller,file,cached,size);
    if (photo && z72_services->stale_photo && z72_services->stale_photo(file,(const u32 *)info)) {
        /* As Pre-Capture does: invalidate it with the native function. The caller then
         * reads it from the card, as after a restart. */
        CALL(0x10567fffu,void,u32)(entry);
        return 0;
    }
    if (!preview || BYTE(info+0x16u)!=0x80u || size) return cached;
    const u32 type=CALL(0x1055df29u,u32,u32)(file);
    if ((type!=4u && type!=5u) || !retry_cached_file(file)) return cached;
    /* The caller reloads the metadata through its original file-task path. */
    return 0;
}

__attribute__((naked)) static u32 preview_metadata_cache(void)
{
    /* The interrupted function holds the file handle in r4 and saved LR at SP+0x14. */
    __asm__ volatile("mov r1, r4\n ldr r2, [sp, #0x14]\n b.w metadata_cached");
}

static u32 be32(const unsigned char *p)
{
    return (u32)p[0]<<24 | (u32)p[1]<<16 | (u32)p[2]<<8 | p[3];
}

static int og_dimensions(u32 width,u32 height)
{
    return (width==2058u && height==1372u) || (width==2070u && height==1380u);
}

/* The native reader has already checked the moov allocation and the current box extent. */
static int og_before_udta(const unsigned char *moov,const unsigned char *udta)
{
    if (!moov || (u32)udta<(u32)moov || be32(moov+4)!=0x6d6f6f76u) return 0;
    const u32 end=(u32)udta-(u32)moov, size=be32(moov);
    if (size<16u || end<8u || end>size-8u) return 0;
    int found=0;
    for (u32 offset=8u;offset<end;) {
        const unsigned char *box=moov+offset;
        if (end-offset<8u) return 0;
        const u32 bytes=be32(box);
        if (bytes<8u || bytes>end-offset) return 0;
        if (be32(box+4)==0x7472616bu) { /* trak */
            for (u32 child=8u;child+8u<=bytes;) {
                const unsigned char *header=box+child;
                const u32 length=be32(header);
                if (length<8u || length>bytes-child) return 0;
                if (length==92u && be32(header+4)==0x746b6864u && !header[8]) {
                    const u32 width=be32(header+84u), height=be32(header+88u);
                    if (!((width|height)&0xffffu) && og_dimensions(width>>16,height>>16)) found=1;
                    break;
                }
                child+=length;
            }
        }
        offset+=bytes;
    }
    return found;
}

static u32 classify_box(u32 context,const unsigned char *type,unsigned char *classification)
{
    const u32 result=CALL(0x1054f825u,u32,u32,const unsigned char *,unsigned char *)(
        context,type,classification);
    if (!playback_ready()) return result;
    const unsigned char *moov=(const unsigned char *)WORD(context+0x318u);
    /* The same file worker scans moov and serves the Nikon preview request. */
    if (moov && type==moov+4) og_context=0;
    if (!result && *classification==0x40u && be32(type-4)==8u &&
        be32(type)==0x75647461u && og_before_udta(moov,type-4)) {
        *classification=0x41u; /* The scanner skips this box and advances by its original length. */
        og_context=context;
    }
    return result;
}

struct og_playback_rate { u32 numerator,denominator; };

static const struct og_playback_rate *preview_rate(u32 context,u32 id,u32 destination)
{
    static const struct og_playback_rate rates[]={{25000u,1000u},{30000u,1001u},{50000u,1000u}};
    if (id!=0x40u || !context || context!=og_context || !destination ||
        destination!=WORD(NIKON_METADATA_BUFFER) || BYTE(context+0xcu)) return 0;
    const u32 width=WORD(context+0x92cu),height=WORD(context+0x930u);
    const u32 duration=WORD(context+0x934u),frames=WORD(context+0x938u);
    const u32 delta=WORD(context+0x944u),timescale=WORD(context+0x948u);
    if (!og_dimensions(width,height) || !frames || !delta || !timescale) return 0;
    for (unsigned i=0;i<sizeof(rates)/sizeof(*rates);++i) {
        const struct og_playback_rate *rate=&rates[i];
        if ((unsigned long long)delta*rate->numerator!=(unsigned long long)timescale*rate->denominator) continue;
        /* The native mvhd reader truncates the movie duration to milliseconds. */
        const u32 divisor=rate->numerator/1000u;
        const unsigned long long frame_ticks=(unsigned long long)frames*rate->denominator;
        const unsigned long long duration_ticks=(unsigned long long)duration*divisor;
        if (frame_ticks>=duration_ticks && frame_ticks-duration_ticks<divisor) return rate;
    }
    return 0;
}

__attribute__((used,noinline)) static u32 metadata_box_size(u32 context,u32 id,u32 *size,u32 destination)
{
    if (playback_ready() && size && preview_rate(context,id,destination)) {
        *size=sizeof(preview_data);
        return 0;
    }
    return CALL(0x1054e12du,u32,u32,u32,u32 *)(context,id,size);
}

__attribute__((naked)) static u32 metadata_size(void)
{
    /* This worker's request copy contains the destination at SP+0x50. */
    __asm__ volatile("ldr r3, [sp, #0x50]\n b.w metadata_box_size");
}

static void write_be16(unsigned char *to,u32 value)
{
    to[0]=(unsigned char)(value>>8);
    to[1]=(unsigned char)value;
}

static void write_be32(unsigned char *to,u32 value)
{
    write_be16(to,value>>16);
    write_be16(to+2u,value);
}

static u32 preview_audio_format(u32 context)
{
    if (WORD(context+0x924u)!=1u || !WORD(context+0x93cu)) return 0;
    const u32 moov=WORD(context+0x318u), entry=WORD(context+0x208u);
    if (!moov || entry<moov) return 0;
    const u32 size=be32((const unsigned char *)moov), offset=entry-moov;
    if (offset>size || size-offset<36u) return 0;

    const unsigned char *audio=(const unsigned char *)entry;
    const u32 bytes=be32(audio),type=be32(audio+4u);
    if (bytes<36u || bytes>size-offset || be32(audio+24)!=0x00020010u || be32(audio+32)!=(48000u<<16))
        return 0;
    if (type==0x736f7774u) return 1u; /* sowt: 16-bit little-endian PCM */
    if (type==0x6d703461u) return 2u; /* mp4a: AAC */
    return 0;
}

static u32 metadata_copy(u32 context,u32 id,unsigned char *destination)
{
    const struct og_playback_rate *rate=playback_ready() ? preview_rate(context,id,(u32)destination) : 0;
    if (!rate) return CALL(0x1054e069u,u32,u32,u32,unsigned char *)(context,id,destination);
    /* The native worker checked this destination's capacity after the size request. */
    const u32 width=WORD(context+0x92cu),height=WORD(context+0x930u);
    for (u32 i=0;i<sizeof(preview_data);++i) destination[i]=preview_data[i];
    write_be32(destination+PREVIEW_FRAMES,WORD(context+0x938u));
    write_be32(destination+PREVIEW_CAPTURE_RATE,rate->numerator);
    write_be32(destination+PREVIEW_CAPTURE_RATE+4u,rate->denominator);
    write_be32(destination+PREVIEW_PLAYBACK_RATE,rate->numerator);
    write_be32(destination+PREVIEW_PLAYBACK_RATE+4u,rate->denominator);
    write_be16(destination+PREVIEW_WIDTH,width);
    write_be16(destination+PREVIEW_HEIGHT,height);
    const u32 audio=preview_audio_format(context);
    if (audio) {
        write_be16(destination+PREVIEW_AUDIO_FORMAT,audio);
        write_be16(destination+PREVIEW_AUDIO_CHANNELS,2);
        write_be16(destination+PREVIEW_AUDIO_BITS,16);
        write_be16(destination+PREVIEW_AUDIO_RATE,48000);
    }
    return 0;
}

__attribute__((naked,noinline)) static u32 decoder_native(const unsigned char *config __attribute__((unused)))
{
    __asm__ volatile("push.w {r4-r9, lr}\n ldr.w pc, 1f\n .p2align 2\n 1: .word 0x106b7fa9");
}

static int decoder_has_4k_slots(u32 count,u32 base)
{
    if (count<5u || count>13u || !base || (base&31u)) return 0;
    const u32 bytes=count*STOCK_4K_FRAME_BYTES;
    /* Group 2 registers one allocation. The driver carves it into count frames. */
    return base<=~0u-bytes && BYTE(VIDEO_FRAME_POOL)==count &&
        BYTE(VIDEO_FRAME_POOL+0xa8u)==1u && WORD(VIDEO_FRAME_POOL+0xa4u)==bytes &&
        WORD(VIDEO_FRAME_POOL+4u)==base && WORD(VIDEO_FRAME_POOL+0x54u)==bytes;
}

static u32 decoder_plane_layout(u32 uv_offset,u32 height,u32 rate,u32 scale,void **output)
{
    if (og_decoder_initializing && uv_offset==STOCK_4K_LUMA_BYTES && height==2160u) {
        uv_offset=OG_LUMA_BYTES;
    }
    return CALL(0x1068cc77u,u32,u32,u32,u32,u32,void **)(uv_offset,height,rate,scale,output);
}

static u32 decoder_init(const unsigned char *config)
{
    if (!playback_ready() || !config) return decoder_native(config);
    const u32 width=WORD(VIDEO+4u), height=WORD(VIDEO+8u);
    const int og=og_dimensions(width,height);
    __atomic_store_n(&og_decoder_ready,0,__ATOMIC_RELEASE);
    u32 result;
    if (og) {
        const u32 count=config[0x18], base=WORD((u32)config+0x1cu);
        /* The native driver uses 1, 2 and 3 for 50, 29.97 and 25 fps. */
        const int ready=config[0]==1u && config[1]>=1u && config[1]<=3u && decoder_has_4k_slots(count,base);
        result=0;
        if (ready) {
            _Alignas(4) unsigned char local[0x24];
            for (unsigned i=0;i<sizeof(local);++i) local[i]=config[i];
            /* Select the 4K slot layout in the driver only. The graph keeps the OG track size. */
            local[0]=0;
            og_decoder_initializing=1;
            result=decoder_native(local);
            og_decoder_initializing=0;
            if (result==1u) __atomic_store_n(&og_decoder_ready,1,__ATOMIC_RELEASE);
        }
    } else result=decoder_native(config);
    return result;
}

static u32 decoder_start(const unsigned char *config)
{
    const u32 result=playback_ready() && og_dimensions(WORD(VIDEO+4u),WORD(VIDEO+8u)) &&
        !__atomic_load_n(&og_decoder_ready,__ATOMIC_ACQUIRE) ? 0 :
        CALL(0x106b8471u,u32,const unsigned char *)(config);
    return result;
}

static void display_input(u32 *descriptor,u32 source)
{
    CALL(0x1055104bu,void,u32 *,u32)(descriptor,source);
    if (source || !playback_ready() || !__atomic_load_n(&og_decoder_ready,__ATOMIC_ACQUIRE)) return;

    const unsigned short *visible=(const unsigned short *)((const unsigned char *)descriptor+0x32u);
    const u32 width=visible[0], height=visible[1];
    const u32 count=BYTE(VIDEO_FRAME_POOL), base=WORD(VIDEO_FRAME_POOL+4u);
    const u32 y=descriptor[0x10u/4u], uv=descriptor[0x14u/4u];
    if (!og_dimensions(width,height) || !decoder_has_4k_slots(count,base) || y<base ||
        y-base>=count*STOCK_4K_FRAME_BYTES || (y-base)%STOCK_4K_FRAME_BYTES ||
        uv-y!=width*((height+15u)&~15u)) return;

    /* Both NV12 planes use the coded row pitch. Keep the scaler's visible rectangle. */
    descriptor[0]=descriptor[1]=OG_CODED_WIDTH;
    descriptor[0x14u/4u]=y+OG_LUMA_BYTES;
}

static const struct {
    struct z72_inline_site site;
    u32 target;
    int entry;
} hooks[]={
    {{0x10551836u,0xfc08f7ffu,0x210148a7u,0x100ffe60u},(u32)display_input,0},
    {{0x106b80ecu,0xfdc3f7d4u,0xd1e52800u,0x100ffe68u},(u32)decoder_plane_layout,0},
    {{0x1055e1eau,0xfee5f009u,0xd0112801u,0x100ffe70u},(u32)preview_metadata_cache,0},
    {{0x106b7fa4u,0x43f0e92du,0x24014e9au,0x100ffe78u},(u32)decoder_init,1},
    {{0x10691cc6u,0xfbd3f026u,0x1000f240u,0x100ffe80u},(u32)decoder_start,0},
    {{0x10692150u,0xf98ef026u,0xe8bdb033u,0x100ffe88u},(u32)decoder_start,0},
    {{0x1054fba0u,0xfe40f7ffu,0xf8d6bbb0u,0x100ffe90u},(u32)classify_box,0},
    {{0x1053555eu,0xfde5f018u,0xd1ef2800u,0x100ffe98u},(u32)metadata_size,0},
    {{0x10535578u,0xfd76f018u,0xd1e22800u,0x100ffea0u},(u32)metadata_copy,0},
};

/* For Export log: 1 when ready, else the hook that failed, from 0x100, and its result. */
static u32 playback_hook_state,playback_hook_retries;
static u32 hook_state(u32 *retries)
{
    *retries=playback_hook_retries;
    return playback_hook_state;
}

/* The other core can be too busy to stop for the change. Playback of cropped photos
 * needs these hooks too, so do not give up at once. */
static enum z72_inline_result install_hook(unsigned i)
{
    enum { TRIES=8 };
    enum z72_inline_result result=Z72_INLINE_BUSY;
    for (u32 tries=0;result==Z72_INLINE_BUSY && tries<TRIES;++tries) {
        if (tries) ++playback_hook_retries;
        result=hooks[i].entry ?
            z72_inline_entry_install(&hooks[i].site,hooks[i].target) :
            z72_inline_call_install(&hooks[i].site,hooks[i].target);
    }
    return result;
}

static void install_playback_hooks(void)
{
    unsigned i=0;
    for (;i<sizeof(hooks)/sizeof(*hooks);++i) {
        const enum z72_inline_result result=install_hook(i);
        if (result==Z72_INLINE_READY) continue;
        playback_hook_state=0x100u+16u*i+result;
        break;
    }
    if (i==sizeof(hooks)/sizeof(*hooks)) {
        playback_hook_state=1;
        __atomic_store_n(&playback_installed,1,__ATOMIC_RELEASE);
        return;
    }
    /* Until every hook is ready, each installed wrapper calls the stock routine. */
    while (i--) {
        if (hooks[i].entry) z72_inline_entry_restore(&hooks[i].site,hooks[i].target);
        else z72_inline_call_restore(&hooks[i].site,hooks[i].target);
    }
}

static void register_services(struct z72_services *services)
{
    services->playback_hooks=hook_state;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_open_gate_playback={
    .register_services=register_services,
    .install_hooks=install_playback_hooks,
};
