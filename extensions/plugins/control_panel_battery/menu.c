/* SPDX-License-Identifier: MIT */
#include "panel.h"
#include "extension_settings.h"
#include "host_version.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { FIRST_ROW=0x37c8u };
static u32 enabled;
static int panel_host_supported;

static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("PANELBAT",0x31544250u,valid);

int panel_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE)!=0; }
int panel_supported(void) { return panel_host_supported; }

void panel_load_settings(void)
{
    panel_host_supported=z72_host_detect()==Z72_HOST_R5;
    if (!panel_host_supported) return;
    __atomic_store_n(&enabled,extension_settings_select(&config)==1,__ATOMIC_RELEASE);
}

int panel_set_enabled(z72_u32 value)
{
    if (!panel_supported()) return 0;
    if (value==(u32)panel_enabled()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&enabled,value,__ATOMIC_RELEASE);
    return 1;
}

static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static u32 *parent_status,parent_row;

static u32 status(void) { return panel_enabled() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],FIRST_ROW+!panel_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!panel_set_enabled(value)) return 1;
    setup_switch_set_status(parent_status,parent_row,value);
    return 0;
}

static u32 on(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return save(1); }
static u32 off(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return save(0); }

static const struct setup_switch_menu *prepare(u32 label,u32 *status_cell,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,FIRST_ROW,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    parent_status=status_cell;
    parent_row=row;
    open_choice=opener;
    return &choice;
}

const struct z72_feature_setup panel_menu={
    /* Nikon's name for this display, as in the stock Control panel brightness
     * row, and only characters the stock menu fonts have. */
    .group=Z72_SETUP_GROUP,.labels={u"Control panel battery %",u"控制面板电量显示",u"控制面板電量顯示"},
    .open=open,.value=status,.prepare=prepare,.visible=panel_supported,
    .help_text={
        u"Show the remaining battery level\nas a percentage on the top control\npanel.",
        u"在机顶控制面板上，以百分比\n显示剩余电量。",
        u"在機頂控制面板上，以百分比\n顯示剩餘電量。",
    }
};
