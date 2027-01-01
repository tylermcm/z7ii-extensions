/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "setup_switch.h"
#include "movie_menu.h"
#include "slow_shutter.h"

typedef z72_u32 u32;
extern const struct z72_diagnostics_source z72_slow_shutter_diagnostics;
enum { ENABLE_ID=0x3249u };
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;
static u32 *parent_status,parent_row;

static void init_page(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ENABLE_ID+!z72_slow_shutter_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(choice.header,choice.callbacks);
}

static u32 apply(u32 on)
{
    if (!z72_slow_shutter_set(on,1)) return 1;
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
    setup_switch_prepare(&choice,ENABLE_ID,actions,init_page);
    choice.title[0]=text;
    choice.title[1]=1;
    parent_status=status;
    parent_row=row;
    open_page=opener;
    return &choice;
}

static u32 status(void)
{
    return z72_slow_shutter_enabled() ? 0xd2u : 0xd1u;
}

static const struct z72_feature_setup slow_menu={
    .group=Z72_MOVIE_GROUP,
    .labels={u"Extended shutter speeds (mode M)",u"视频慢门 (M)",u"影片慢門 (M)"},
    .open=open,
    .value=status,
    .prepare=prepare,
    .help_text={
        u"Use longer shutter speeds in movie\nmode M. Exit the 1372P Open Gate\nframe size before enabling.",
        u"扩展视频 M 档的慢速快门。\n开启前请先退出 1372P Open Gate\n画面尺寸。",
        u"延長短片 M 模式的快門速度範圍。\n啟用前請先退出 1372P Open Gate\n畫面大小。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_slow_shutter={
    .setup=&slow_menu,
    .settings_profiles=z72_slow_shutter_profiles,
    .movie_timing=&z72_slow_timing,
    .diagnostics=&z72_slow_shutter_diagnostics,
};
