/* SPDX-License-Identifier: MIT */
#include "iso.h"
#include "extension_settings.h"
#include "features.h"
#include "setup_switch.h"

enum { ISO_ENABLE_ID=0x2fe2u };
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static z72_u32 *parent_status, parent_row;
extern const struct extension_settings_profile iso_settings_profiles[];

static void iso_page_init(const z72_u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ISO_ENABLE_ID+!iso_enabled());
}

static z72_u32 open_iso_shortcut(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static z72_u32 apply_iso_shortcut(z72_u32 enabled)
{
    if (!iso_set_enabled(enabled)) return 1;
    setup_switch_set_status(parent_status,parent_row,enabled);
    return 0;
}

static z72_u32 enable_iso(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply_iso_shortcut(1);
}

static z72_u32 disable_iso(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return apply_iso_shortcut(0);
}

static const struct setup_switch_menu *iso_menu_prepare(z72_u32 text,z72_u32 *status,
                                                       z72_u32 row,z72_open_setup_choice open)
{
    const z72_menu_callback actions[]={enable_iso,disable_iso};
    setup_switch_prepare(&choice,ISO_ENABLE_ID,actions,iso_page_init);
    choice.title[0]=text;
    choice.title[1]=1;
    parent_status=status;
    parent_row=row;
    open_choice=open;
    return &choice;
}

static int iso_reset_custom(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=iso_enabled(); return 1; }
    const z72_u32 next=phase==Z72_RESET_RESTORE ? state[0] : 0;
    return (phase==Z72_RESET_APPLY && iso_enabled()==next) || iso_set_enabled(next);
}

static z72_u32 iso_menu_value(void)
{
    return iso_enabled() ? 0xd2u : 0xd1u;
}

static const struct z72_feature_setup iso_setup={
    .labels={u"Double-press ISO shortcut",u"按两次 ISO 切换",u"按兩次 ISO 切換"},
    .open=open_iso_shortcut,
    .value=iso_menu_value,
    .prepare=iso_menu_prepare,
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_iso_double_click={
    .reset_custom=iso_reset_custom,
    .observe_input=iso_double_click_input,
    .update_live=iso_double_click_update,
    .setup=&iso_setup,
    .settings_profiles=iso_settings_profiles,
};
