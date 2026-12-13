/* SPDX-License-Identifier: MIT */
#include "starlight.h"
#include "diagnostics.h"
#include "extension_settings.h"
#include "photo_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { STARLIGHT_ENABLE_ID=0x3620u };
static u32 enabled;
static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("STARLITE",0x31564c53u,valid);
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup starlight_menu;
int starlight_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE)!=0; }
static void apply(const u32 *words,u32 count)
{
    (void)count;
    __atomic_store_n(&enabled,words[0],__ATOMIC_RELEASE);
}
static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};
static u32 status(void) { return starlight_enabled() && starlight_available() ? 0xd2u : 0xd1u; }

void starlight_activation_refused(void)
{
    z72_photo_menu_refresh_status(&starlight_menu);
}

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],STARLIGHT_ENABLE_ID+(status()==0xd1u));
}
static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return open_choice(choice.header,choice.callbacks);
}
static u32 save(u32 value)
{
    if (value && !starlight_available()) return 1;
    if (!extension_settings_save(&config,value)) return 1;
    z72_photo_menu_refresh_status(&starlight_menu);
    return 0;
}
static u32 on(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(1); }
static u32 off(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(0); }
static const struct setup_switch_menu *prepare(u32 label,u32 *cell,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,STARLIGHT_ENABLE_ID,actions,init);
    choice.title[0]=label;choice.title[1]=1;
    (void)cell; (void)row;
    open_choice=opener;
    return &choice;
}
/* Help text for the ? key, with Nikon-style explicit line breaks. */
static const unsigned short *const help_text[][1]={
    {
        u"Brighten the photo live view display\n"
        u"so you can frame more easily in the\n"
        u"dark. Pictures are not affected.\n"
        u"Shadows are brightened most;\n"
        u"highlights change little.\n"
        u"If the effect does not appear right\n"
        u"away, open a menu and return to live\n"
        u"view.",
    },
    {
        u"提亮照片取景画面，便于在暗处构\n"
        u"图。不影响拍摄的照片。\n"
        u"阴影处提亮最明显，高光处变化较\n"
        u"小。\n"
        u"如果效果没有立即出现，请进入菜\n"
        u"单后再返回取景。",
    },
    {
        u"提亮照片取景畫面，便於在暗處構\n"
        u"圖。不影響拍攝的照片。\n"
        u"陰影處提亮最明顯，高光處變化較\n"
        u"小。\n"
        u"如果效果沒有立即出現，請進入選\n"
        u"單後再返回取景。",
    },
};
static const unsigned short *help(z72_u32 language,z72_u32 offset) { (void)offset; return help_text[language][0]; }
static const struct z72_feature_setup starlight_menu={
    .group=Z72_PHOTO_GROUP,.labels={u"Starlight view",u"星光视图",u"星光檢視"},
    .label_count=2,.label=help,.open=open,.value=status,.prepare=prepare,.help=1
};
static const struct z72_diagnostics_source diagnostics={"starlight",starlight_diagnostics};

__attribute__((visibility("hidden"))) const struct z72_feature z72_starlight_view={
    .setup=&starlight_menu,.settings_profiles=profiles,.after_live=starlight_update,.after_live_idle=starlight_update,
    .diagnostics=&diagnostics
};
