/* SPDX-License-Identifier: MIT */
#include "people.h"
#include "photo_menu.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { PEOPLE_ENABLE_ID=0x3650u };
static u32 people_epoch;
static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("PEOPLEAF",0x31464150u,valid);
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup people_menu;

u32 people_af_enabled_epoch(void)
{
    u32 value=__atomic_load_n(&people_epoch,__ATOMIC_ACQUIRE);
    return value&1u ? value : 0;
}

static void apply(const u32 *words,u32 count)
{
    (void)count;
    if (words[0]!=!!people_af_enabled_epoch()) __atomic_add_fetch(&people_epoch,1u,__ATOMIC_RELEASE);
}

static const u32 defaults[]={1};
static const struct extension_settings_profile profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

static u32 status(void) { return people_af_enabled_epoch() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],PEOPLE_ENABLE_ID+!people_af_enabled_epoch());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config,value)) return 1;
    z72_photo_menu_refresh_status(&people_menu);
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
    setup_switch_prepare(&choice,PEOPLE_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    open_choice=opener;
    return &choice;
}

static const struct z72_feature_setup people_menu={
    .group=Z72_PHOTO_GROUP,
    .labels={u"Enhanced face detection",u"增强人脸识别",u"增強人臉辨識"},
    .open=open,.value=status,.prepare=prepare
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_people_af={
    .setup=&people_menu,.settings_profiles=profiles,.prepare_hooks=people_af_ready,
    .install_hooks=people_af_install,.diagnostics=&people_af_diagnostics
};
