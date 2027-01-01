/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "menu_font.h"
#include "photo_menu.h"
#include "extension_settings.h"
#include "setup_switch.h"
#include "subject_af.h"

typedef z72_u32 u32;
enum { TRACKING_ENABLE_ID=0x3654u };
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup tracking_menu;

static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFTRACK",0x31525441u,valid);

static void apply(const u32 *words,u32 count)
{
    (void)count;
    z72_subject_af_tracking_set(words[0]);
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

static u32 status(void) { return z72_subject_af_tracking_enabled() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],TRACKING_ENABLE_ID+!z72_subject_af_tracking_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config,value)) return 1;
    z72_photo_menu_refresh_status(&tracking_menu);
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
    setup_switch_prepare(&choice,TRACKING_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    open_choice=opener;
    return &choice;
}

/* C 1.70's Simplified Chinese face has no outline for 追. Use the
 * Traditional Chinese outline for that character in both titles. */
static const struct z72_menu_glyph glyphs[]={
    {0x0000,207,0x109f3a34u},
    {0x4f18,269,0x10a2693fu}, /* 优 */
    {0x4f73,225,0x10a08db5u}, /* 佳 */
    {0x5316,230,0x10a06e7bu}, /* 化 */
    {0x6700,328,0x10a2cf7du}, /* 最 */
    {0x7126,317,0x10a09f03u}, /* 焦 */
    {0x8ffd,310,0x109a25b9u}, /* 追 */
};
static const unsigned short font_labels[]={0};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,1};

static const struct z72_feature_setup tracking_menu={
    .group=Z72_PHOTO_GROUP,.menu_font=&font,
    .labels={u"AF-C tracking optimization",u"追焦优化",u"追焦最佳化"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Improve AF-C tracking for birds\nand aircraft in photo mode. Select\na matching subject AF area.",
        u"优化照片模式中鸟类、飞机的 AF-C\n追焦。请选择匹配的主体 AF 区域。",
        u"最佳化相片模式中鳥類、飛機的\nAF-C 追焦。請選擇對應的主體\nAF 區域。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_afc_tracking={
    .setup=&tracking_menu,.settings_profiles=profiles
};
