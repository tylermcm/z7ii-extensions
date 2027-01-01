/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"
#include "features.h"
#include "inline_call.h"
#include "movie_capture.h"
#include "movie_menu.h"
#include "settings.h"
#include "setup_switch.h"
#include "services.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(const volatile u32 *)(a))
#define HALF(a) (*(const volatile unsigned short *)(a))

enum {
    MODE_TABLE=0x10918ad4u, UHD_25_HIGH=6,
    STOCK_PEAK=144000000u, STOCK_AVERAGE=120000000u,
    RECORD_LOOKUP_RETURN=0x10485bffu, ON_ID=0x324bu
};

struct video_mode {
    u32 dimensions,timescale,frame_duration,reserved,gop,peak,average,flags;
};

/* Stock C 1.70 high-quality rows only. All values here are in Mbps. */
static const struct {
    unsigned char size,rate,stock_peak,stock_average,peak,average;
} bitrate_overrides[]={
    [4]={0,2,144,120,156,130},  /* 4K 30p */
    [6]={0,3,144,120,156,130},  /* 4K 25p */
    [8]={0,4,144,120,156,130},  /* 4K 24p */
    [10]={1,0,56,48,72,60},    /* 1080 60p */
    [12]={1,1,56,48,72,60},    /* 1080 50p */
    [14]={1,2,28,24,48,40},    /* 1080 30p */
    [16]={1,3,28,24,48,40},    /* 1080 25p */
    [18]={1,4,28,24,48,40},    /* 1080 24p */
};

static const struct z72_inline_site profile_call={
    .site=0x105210a4u,.original=0xff7af7ffu,.continuation=0x1000f89du,.island=0x100fffa0u
};
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;
static u32 *parent_status,parent_row;
static enum z72_inline_result hook_result;
static const char *last_profile_change="none";
static struct {
    u32 valid,mode_index,dimensions,timescale,frame_duration,profile,peak,average;
    u32 open_gate;
} last_record;
static u32 record_lock;

static u32 current_profile(void)
{
    return hook_result==Z72_INLINE_READY && z72_bitrate_profile();
}

__attribute__((used,noinline))
static void *copy_profile(const unsigned char *request,struct video_mode *output,u32 caller)
{
    unsigned char index;
    CALL(0x10520f9du,void,const void *,unsigned char *)(request,&index);
    const struct video_mode *table=(const struct video_mode *)MODE_TABLE;
    void *result=CALL(0x10360f44u,void *,void *,const void *,u32)(output,&table[index],sizeof(*output));
    u32 profile=z72_bitrate_profile();
    const int record_lookup=caller==RECORD_LOOKUP_RETURN;
    const int stock_pipeline=!z72_movie_mode_claimed(Z72_MOVIE_OPEN_GATE);
    /* Only the recording constructor passes rates to the expanded H.264 encoder. */
    const int open_gate=record_lookup && !stock_pipeline && request[0]==1u &&
        z72_services->open_gate_rate && z72_services->open_gate_rate(request[1]);
    if ((stock_pipeline || open_gate) && profile && index<sizeof(bitrate_overrides)/sizeof(bitrate_overrides[0]) &&
        bitrate_overrides[index].peak &&
        request[0]==bitrate_overrides[index].size && request[1]==bitrate_overrides[index].rate &&
        request[2]==0 &&
        output->peak==1000000u*bitrate_overrides[index].stock_peak &&
        output->average==1000000u*bitrate_overrides[index].stock_average) {
        output->peak=1000000u*bitrate_overrides[index].peak;
        output->average=1000000u*bitrate_overrides[index].average;
    }
    /* The recording format constructor shares this lookup with estimates. */
    if ((stock_pipeline || open_gate) && record_lookup &&
        !__atomic_exchange_n(&record_lock,1,__ATOMIC_ACQUIRE)) {
        last_record.valid=1;
        last_record.mode_index=index;
        last_record.dimensions=output->dimensions;
        last_record.timescale=output->timescale;
        last_record.frame_duration=output->frame_duration;
        last_record.profile=profile;
        last_record.peak=output->peak;
        last_record.average=output->average;
        last_record.open_gate=open_gate;
        __atomic_store_n(&record_lock,0,__ATOMIC_RELEASE);
    }
    return result;
}

__attribute__((naked))
static void copy_profile_hook(void)
{
    /* The original caller saved {r3,r4,r5,lr}, with the destination in r4.
     * Pass its return address to distinguish format setup from estimates. */
    __asm__ volatile("mov r1,r4\n ldr r2,[sp,#12]\n bl copy_profile\n pop {r3,r4,r5,pc}");
}

static int install_profile_hook(void)
{
    if (hook_result==Z72_INLINE_READY) return 1;
    const struct video_mode *mode=(const struct video_mode *)MODE_TABLE+UHD_25_HIGH;
    if (HALF(0x1052109eu)!=0xb538u || WORD(0x105210a0u)!=0x4669460cu ||
        WORD(0x105210dcu)!=MODE_TABLE || mode->dimensions!=((2160u<<16)|3840u) ||
        mode->timescale!=25000u || mode->frame_duration!=1000u ||
        mode->peak!=STOCK_PEAK || mode->average!=STOCK_AVERAGE) {
        hook_result=Z72_INLINE_MISMATCH;
        return 0;
    }
    hook_result=z72_inline_call_install(&profile_call,(u32)copy_profile_hook);
    return hook_result==Z72_INLINE_READY;
}

static void choice_init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ON_ID+!current_profile());
}

static u32 open_choice(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(choice.header,choice.callbacks);
}

static u32 apply_profile(u32 next)
{
    if (next && !install_profile_hook()) {
        last_profile_change="hook_failed";
        return 1;
    }
    if (!z72_bitrate_save_profile(next)) {
        last_profile_change="save_failed";
        return 1;
    }
    last_profile_change="saved";
    z72_movie_menu_switch_status(parent_status,parent_row,next);
    return 0;
}

static u32 set_raised(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply_profile(1);
}

static u32 set_stock(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply_profile(0);
}

static const struct setup_switch_menu *prepare(u32 text,u32 *status,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={set_raised,set_stock};
    setup_switch_prepare(&choice,ON_ID,actions,choice_init);
    choice.title[0]=text;
    choice.title[1]=1;
    parent_status=status;
    parent_row=row;
    open_page=opener;
    return &choice;
}

static void start(void)
{
    /* Observe stock recordings as well as those with the higher target. */
    install_profile_hook();
    z72_movie_menu_switch_status(parent_status,parent_row,current_profile());
}

static u32 status(void) { return current_profile() ? 0xd2u : 0xd1u; }

static void collect(struct z72_diagnostic_log *log)
{
    const char *const hook_labels[]={
        [Z72_INLINE_BUSY]="busy",[Z72_INLINE_READY]="ready",[Z72_INLINE_MISMATCH]="mismatch"
    };
    z72_diagnostics_text(log,"hook",hook_labels[hook_result]);
    z72_diagnostics_u32(log,"profile_on",current_profile());
    z72_diagnostics_text(log,"last_profile_change",last_profile_change);
    const char drive=z72_bitrate_settings_drive();
    z72_diagnostics_text(log,"settings_volume",drive=='A' ? "A:" : drive=='B' ? "B:" : "none");
    if (__atomic_exchange_n(&record_lock,1,__ATOMIC_ACQUIRE)) {
        z72_diagnostics_text(log,"record_snapshot","busy");
        return;
    }
    const __typeof__(last_record) snapshot=last_record;
    __atomic_store_n(&record_lock,0,__ATOMIC_RELEASE);
    z72_diagnostics_u32(log,"record_available",snapshot.valid);
    if (!snapshot.valid) return;
    z72_diagnostics_u32(log,"last_profile_on",snapshot.profile);
    z72_diagnostics_u32(log,"last_mode_index",snapshot.mode_index);
    z72_diagnostics_u32(log,"last_width",snapshot.dimensions&0xffffu);
    z72_diagnostics_u32(log,"last_height",snapshot.dimensions>>16);
    z72_diagnostics_u32(log,"last_timescale",snapshot.timescale);
    z72_diagnostics_u32(log,"last_frame_duration",snapshot.frame_duration);
    z72_diagnostics_u32(log,"last_lookup_peak_bps",snapshot.peak);
    z72_diagnostics_u32(log,"last_lookup_average_bps",snapshot.average);
    z72_diagnostics_u32(log,"last_open_gate",snapshot.open_gate);
}

static const struct z72_diagnostics_source diagnostics={"video_bitrate",collect};
static const struct z72_feature_setup menu={
    .group=Z72_MOVIE_BOTTOM_GROUP,.labels={u"Increase video bitrate",u"提升视频码率",u"提升視訊碼率"},
    .open=open_choice,.value=status,.prepare=prepare,
    .help_text={
        u"Raise the target bitrate for\nsupported high-quality movie sizes\nand frame rates, including 1372P.",
        u"提高受支持规格的高画质录像码率，\n包括 1372P Open Gate。",
        u"提高支援規格的高品質短片位元率，\n包括 1372P Open Gate。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_movie_bitrate={
    .setup=&menu,.settings_profiles=z72_bitrate_profiles,.install_hooks=start,.diagnostics=&diagnostics
};
