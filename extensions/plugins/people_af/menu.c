/* SPDX-License-Identifier: MIT */
#include "people.h"
#include "af_mode.h"
#include "subject_af_face.h"
#include "photo_menu.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { PEOPLE_ENABLE_ID=0x3650u };
static u32 people_epoch[2];
/* The menu being edited can differ from the live-view selector. */
static u32 edit_bank;
static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file config[]={
    Z72_EXTENSION_SETTINGS("PEOPLEAF",0x31464150u,valid),
    Z72_EXTENSION_SETTINGS("PEOPMOV",0x314d4150u,valid),
};
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup people_menu;

static u32 enabled_epoch(u32 bank)
{
    u32 value=__atomic_load_n(&people_epoch[bank],__ATOMIC_ACQUIRE);
    return value&1u ? value : 0;
}

static u32 runtime_epoch(u32 bank)
{
    u32 route=z72_subject_af_face_epoch(Z72_FACE_PEOPLE);
    return route ? route : enabled_epoch(bank);
}

u32 people_af_enabled_epoch(void)
{
    u32 bank=z72_af_bank();
    return bank<=Z72_AF_MOVIE ? runtime_epoch(bank) : 0;
}

/* Keep property calls out of the peer polling loop. */
int people_af_poll_current(u32 focus,u32 epoch)
{
    u32 bank=focus>>8;
    return bank<=Z72_AF_MOVIE && bank==z72_af_selector() && epoch==runtime_epoch(bank);
}

static void set_enabled(u32 bank,u32 value)
{
    if (value!=!!enabled_epoch(bank)) __atomic_add_fetch(&people_epoch[bank],1u,__ATOMIC_RELEASE);
}

static void apply_photo(const u32 *words,u32 count)
{
    (void)count;
    set_enabled(Z72_AF_PHOTO,words[0]);
}

static void apply_movie(const u32 *words,u32 count)
{
    (void)count;
    set_enabled(Z72_AF_MOVIE,words[0]);
}

static const u32 defaults[]={1};
static const struct extension_settings_profile profiles[]={
    {.file=&config[Z72_AF_PHOTO],.defaults=defaults,.count=1,.apply=apply_photo},
    {.file=&config[Z72_AF_MOVIE],.defaults=defaults,.count=1,.apply=apply_movie},
    {0},
};

static u32 status(void) { return enabled_epoch(Z72_AF_PHOTO) ? 0xd2u : 0xd1u; }
static u32 movie_status(void) { return enabled_epoch(Z72_AF_MOVIE) ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],PEOPLE_ENABLE_ID+!enabled_epoch(edit_bank));
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (!z72_setup_menu_can_open()) return 1;
    edit_bank=Z72_AF_PHOTO;
    return open_choice(choice.header,choice.callbacks);
}

static u32 open_movie(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (!z72_setup_menu_can_open()) return 1;
    edit_bank=Z72_AF_MOVIE;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config[edit_bank],value)) return 1;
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

static const struct z72_feature_setup movie_menu={.open=open_movie,.value=movie_status};

static const struct z72_feature_setup people_menu={
    .group=Z72_PHOTO_GROUP,.movie=&movie_menu,
    .labels={u"Enhanced face detection",u"增强人脸识别",u"增強人臉辨識"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Improve face and eye detection\nwhen using a people-detection\nAF area.",
        u"使用支持人物识别的 AF 区域时，\n增强人脸和人眼识别。",
        u"使用支援人物辨識的 AF 區域時，\n增強人臉和人眼辨識。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_people_af={
    .setup=&people_menu,.settings_profiles=profiles,.prepare_hooks=people_af_ready,
    .install_hooks=people_af_install,.diagnostics=&people_af_diagnostics
};
