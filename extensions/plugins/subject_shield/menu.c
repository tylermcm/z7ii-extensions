/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "photo_menu.h"
#include "extension_settings.h"
#include "setup_switch.h"
#include "subject_af.h"

#if defined(Z72_BIRD_S4) && !defined(Z72_AF_SELECTION_TRIAL)
typedef z72_u32 u32;
enum { SHIELD_ENABLE_ID=0x3670u };
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup shield_menu;

static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFSHIELD",0x31484641u,valid);

static void apply(const u32 *words,u32 count)
{
    (void)count;
    z72_subject_af_meter_set(words[0]);
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

static u32 status(void) { return z72_subject_af_meter_enabled() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],SHIELD_ENABLE_ID+!z72_subject_af_meter_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config,value)) return 1;
    z72_photo_menu_refresh_status(&shield_menu);
    return 0;
}

static u32 on(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(1);
}

static u32 off(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(0);
}

static const struct setup_switch_menu *prepare(u32 label,u32 *status_cell,u32 row,z72_open_setup_choice opener)
{
    (void)status_cell; (void)row;
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,SHIELD_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    open_choice=opener;
    return &choice;
}

static const struct z72_feature_setup shield_menu={
    .group=Z72_PHOTO_GROUP,.movie=&shield_menu,
    .labels={u"Subject AF occlusion guard",u"主体识别 AF 防遮挡",u"主體辨識 AF 防遮擋"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Help subject AF stay on the target\nwhen branches or other foreground\nobjects interrupt it. Use subject\nAF in photo mode.",
        u"当前景树枝等遮住主体时，帮助\n主体识别 AF 保持对焦。适用于照\n片模式的主体识别区域。",
        u"當前景樹枝等遮住主體時，協助\n主體辨識 AF 保持對焦。適用於相\n片模式的主體辨識區域。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_subject_shield={
    .setup=&shield_menu,.settings_profiles=profiles,.install_hooks=z72_subject_af_meter_install,
    .diagnostics=&z72_subject_af_meter_diagnostics
};
#else
const struct z72_feature z72_subject_shield={0};
#endif
