/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "setup_switch.h"
#include "playback_menu.h"
#include "extension_settings.h"
#include "inverted.h"
#include "menu_font.h"
#include "title_glyphs.h"

typedef z72_u32 u32;
enum { ENABLE_ID=0x2e60u };
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;
static u32 *parent_status,parent_row;

static void init_page(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ENABLE_ID+!photo_play_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(choice.header,choice.callbacks);
}

static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("INVDEV",0x31564e49u,valid);

static u32 apply(u32 on)
{
    if (on==photo_play_enabled()) return 0;
    if (!extension_settings_save(&settings,on)) return 1;
    photo_play_set_enabled(on);
    z72_playback_switch_status(parent_status,parent_row,on);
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
    /* Use the same ON/OFF text as the stock Rotate tall playback page. */
    choice.rows[0][0]=0x179u;
    choice.rows[1][0]=0x17au;
    choice.title[0]=text;
    choice.title[1]=1;
    parent_status=status;
    parent_row=row;
    open_page=opener;
    return &choice;
}

static u32 status(void)
{
    return photo_play_enabled() ? 0xd2u : 0xd1u;
}

static void restore(void)
{
    int value=extension_settings_select(&settings);
    photo_play_set_enabled(value<0 ? 1u : (u32)value);
}

static int prepare_hooks(void)
{
    return photo_prefill_prepare() && photo_draw_prepare();
}

/* Sorted C 1.70 outlines for both Chinese titles. Only 倒 needs an external glyph. */
static const struct z72_menu_glyph title_glyphs[]={
    {0,207,0x109f3a34u},      /* missing glyph */
    {0x5012,sizeof(playback_u5012),(u32)playback_u5012},
    {0x5411,156,0x10a21b40u}, /* 向 */
    {0x65b9,187,0x10a01586u}, /* 方 */
    {0x65cb,400,0x10a23768u}, /* 旋 */
    {0x7f6e,232,0x10a2ad4eu}, /* 置 */
    {0x81f3,200,0x10a2ab03u}, /* 至 */
    {0x8f49,590,0x109c98b5u}, /* 轉 */
    {0x8f6c,424,0x10a2c001u}, /* 转 */
};
static const unsigned short title_labels[]={0};
static const struct z72_menu_font title_font={
    title_glyphs,sizeof(title_glyphs)/sizeof(*title_glyphs),title_labels,1
};

static const struct z72_feature_setup playback_setup={
    .menu_font=&title_font,
    .group=Z72_PLAYBACK_GROUP,
    .labels={u"Rotate inverted",u"旋转至倒置方向",u"旋轉至倒置方向"},
    .open=open,
    .value=status,
    .prepare=prepare,
    .help_text={
        u"Rotate upside-down horizontal\nphotos to the correct orientation\nin camera playback.",
        u"在机内回放时，将倒置横拍的照片\n旋转到正确方向。",
        u"在相機重播時，將倒置橫拍的相片\n旋轉到正確方向。",
    }
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_inverted_playback={
    .setup=&playback_setup,
    .playback=&photo_play_client,
    .prepare_hooks=prepare_hooks,
    .load_settings=restore,
    .install_hooks=photo_prefill_install,
    .handle_draw=photo_draw_playback,
};
