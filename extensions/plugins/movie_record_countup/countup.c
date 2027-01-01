/* SPDX-License-Identifier: MIT */
#include "display_state.h"
#include "extension_settings.h"
#include "features.h"
#include "inline_call.h"
#include "movie_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { ON_ID=0x3740u, MOVIE_PHASE=0xb1811788u, MOVIE_ELAPSED_MS=0xb202ddd0u+0x1c0u };

/* The LCD and EVF share this text submission for both timer rows. */
static const struct z72_inline_site time_text={
    .site=0x105254eeu,.original=0xfb4df7feu,.continuation=0x780048beu,.island=0x100ffb08u
};
static enum z72_inline_result time_hook;
static u32 enabled;
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;
static u32 *parent_status,parent_row;

static u32 timer_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_RELAXED); }

static void submit_time(u32 kind,u32 widget,u32 part,const char *text,u32 style)
{
    char elapsed_text[11];
    if (timer_enabled() && Z72_DISPLAY_BYTE(MOVIE_PHASE)==1u &&
        text[0]>='0' && text[0]<='9') {
        /* This GUI cache is also the elapsed operand of the native countdown.
         * Keep its dirty checks, low-time blinking and placeholder handling. */
        const u32 seconds=Z72_DISPLAY_WORD(MOVIE_ELAPSED_MS)/1000u;
        const u32 minutes=seconds/60u;
        u32 (*format)(char *,u32,const char *,...)=(void *)0x103fd621u;
        if (minutes<60u) format(elapsed_text,sizeof(elapsed_text),"%02u:%02u",minutes,seconds%60u);
        else format(elapsed_text,sizeof(elapsed_text),"%u:%02u:%02u",minutes/60u,minutes%60u,seconds%60u);
        text=elapsed_text;
    }
    Z72_SWITCH_CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(kind,widget,part,text,style);
}

static enum z72_inline_result install_timer(void)
{
    if (time_hook==Z72_INLINE_BUSY)
        time_hook=z72_inline_call_install(&time_text,(u32)submit_time);
    return time_hook;
}

static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("RECTIMER",0x314d4954u,valid);

static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (words[0] && install_timer()==Z72_INLINE_BUSY) return 0;
    __atomic_store_n(&enabled,words[0] && time_hook==Z72_INLINE_READY,__ATOMIC_RELAXED);
    return 1;
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

static void init_page(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ON_ID+!timer_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(choice.header,choice.callbacks);
}

static u32 apply(u32 on)
{
    if ((on && install_timer()!=Z72_INLINE_READY) || !extension_settings_save(&settings,on)) return 1;
    __atomic_store_n(&enabled,on,__ATOMIC_RELAXED);
    z72_movie_menu_switch_status(parent_status,parent_row,on);
    return 0;
}

static u32 enable(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply(1);
}

static u32 disable(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply(0);
}

static const struct setup_switch_menu *prepare(u32 text,u32 *status,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={enable,disable};
    setup_switch_prepare(&choice,ON_ID,actions,init_page);
    choice.title[0]=text;
    choice.title[1]=1;
    parent_status=status;
    parent_row=row;
    open_page=opener;
    return &choice;
}

static u32 status(void) { return timer_enabled() ? 0xd2u : 0xd1u; }

static const struct z72_feature_setup menu={
    .group=Z72_MOVIE_BOTTOM_GROUP,
    .labels={u"Recording count-up timer",u"录制正计时",u"錄製正計時"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Show elapsed recording time\nwhile recording a movie.",
        u"录制视频时显示已经录制的时长。",
        u"錄製短片時顯示已錄製的時間。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_movie_record_countup={
    .setup=&menu,.settings_profiles=profiles,
};
