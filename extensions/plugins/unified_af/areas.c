/* SPDX-License-Identifier: MIT */
#include "unified_af.h"
#include "photo_af.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "subject_areas.h"
#include "wide_subject.h"
#include "icons.h"

typedef z72_u32 u32;
enum { UNIFIED_ENABLE_ID=0x3656u };
static u32 enabled[2],edit_bank;
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup unified_menu;

static int switch_valid(u32 value) { return value<=1; }

static struct extension_settings_file config[]={
    Z72_EXTENSION_SETTINGS("UNIFPHT",0x31504655u,switch_valid),
    Z72_EXTENSION_SETTINGS("UNIFMOV",0x314d4655u,switch_valid),
};

int unified_af_enabled(u32 bank)
{
    if (bank==Z72_AF_MOVIE && z72_c_photo_settings()) bank=Z72_AF_PHOTO;
    return bank<=Z72_AF_MOVIE && __atomic_load_n(&enabled[bank],__ATOMIC_ACQUIRE);
}

static void set_enabled(u32 bank,u32 value)
{
    if (value!=__atomic_exchange_n(&enabled[bank],value,__ATOMIC_ACQ_REL))
        z72_subject_af_invalidate(&unified_detector,bank);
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

static int available(u32 bank) { return unified_af_enabled(bank) && z72_af_available(bank); }
static int prepare_detector(void) { return unified_af_enabled(z72_af_bank()) && z72_subject_af_prepare(); }

static int valid(u32 value);
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("UNIFAF",0x32464e55u,valid);
static struct z72_subject_areas pair={
    .file=&cfg,.detector=&unified_detector,.prepare=prepare_detector,.wide=2,.automatic=1
};
static int valid(u32 value) { return z72_subject_areas_valid(&pair,value); }
static int restore(const u32 *words,u32 count)
{
    (void)count;
    return z72_subject_areas_restore(&pair,words[0]);
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&config[Z72_AF_PHOTO],.defaults=defaults,.count=1,.apply=apply_photo},
    {.file=&config[Z72_AF_MOVIE],.defaults=defaults,.count=1,.apply=apply_movie},
    {.file=&cfg,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=Z72_AF_SELECTION_MASK},
    {0},
};

static void update(void) { z72_subject_areas_update(&pair); }
static int leave(u32 bank) { return z72_subject_areas_leave(&pair,bank); }
static int select_wide(u32 bank) { return z72_subject_areas_select(&pair,bank,Z72_SUBJECT_AF_WIDE); }
static int select_auto(u32 bank) { return z72_subject_areas_select(&pair,bank,Z72_SUBJECT_AF_AUTO); }
static int wide_selected(u32 bank) { return z72_subject_areas_selected(&pair,bank,Z72_SUBJECT_AF_WIDE); }
static int auto_selected(u32 bank) { return z72_subject_areas_selected(&pair,bank,Z72_SUBJECT_AF_AUTO); }
static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_UNIFIED_WIDE,.base_row=5,.available=available,.selected=wide_selected,.select=select_wide,.leave=leave},
    {.target=Z72_AF_UNIFIED_AUTO,.base_row=8,.available=available,.selected=auto_selected,.select=select_auto,.leave=leave},
    {0}
};

static struct wide_subject_provider subject={
    .backing_subject=Z72_SUBJECT_AF_BACKING,.prepare=prepare_detector,.detector=&unified_detector
};
static int register_subject(void) { return wide_register_subject(WIDE_SUBJECT_UNIFIED,&subject); }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Wide-area AF (auto detect)",u"Auto-area AF (auto detect)",u"Auto detection"},
        {u"宽区域 AF（自动）",u"自动区域 AF（自动）",u"自动识别"},
        {u"寬區域 AF（自動）",u"自動區域 AF（自動）",u"自動識別"}
    };
    return labels[language][offset];
}

static void bind(u32 first,u32 icon)
{
    for (u32 i=0;i<2;++i) {
        areas[i].label=first+i;
        areas[i].icon=icon+2*i;
        areas[i].outline=areas[i].icon+1;
    }
    subject.label=first+2;
    subject.icon=icon;
}

#define IMAGE(data) {0x100,sizeof(data),{0,0},data}
static const struct z72_icon_resource images[]={
    IMAGE(unified_wide_foreground),IMAGE(unified_wide_outline),IMAGE(unified_auto_foreground),IMAGE(unified_auto_outline)
};
static const struct z72_menu_resources resources={.labels=3,.label=label,.icons=4,.images=images,.bind=bind};

static u32 status(void) { return unified_af_enabled(Z72_AF_PHOTO) ? 0xd2u : 0xd1u; }
static u32 movie_status(void) { return unified_af_enabled(Z72_AF_MOVIE) ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],UNIFIED_ENABLE_ID+!unified_af_enabled(edit_bank));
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
    z72_photo_menu_refresh_status(&unified_menu);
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
    setup_switch_prepare(&choice,UNIFIED_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    open_choice=opener;
    return &choice;
}

static const struct z72_feature_setup movie_menu={.open=open_movie,.value=movie_status};

static const struct z72_feature_setup unified_menu={
    .group=Z72_PHOTO_GROUP,.movie=&movie_menu,
    .labels={u"Auto subject detection",u"自动主体识别",u"自動主體辨識"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Choose an auto-detect Wide-area\nor Auto-area AF mode to let the\ncamera identify the subject type.",
        u"选择宽区域 AF 或自动区域 AF 的\n自动识别选项，让相机判断主体类型。",
        u"選擇寬區域 AF 或自動區域 AF 的\n自動辨識選項，讓相機判斷主體類型。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_unified_af={
    .setup=&unified_menu,.resources=&resources,.photo_af=areas,.prepare_hooks=register_subject,.settings_profiles=profiles,.update_live=update,
    .subject_af=&unified_detector
};
