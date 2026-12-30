/* SPDX-License-Identifier: MIT */
#include "hplus.h"
#include "extension_settings.h"
#include "photo_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { ENABLE_ID=0x3840u };
static u32 enabled;
static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("HPLUS",0x31504c48u,valid);
static const struct z72_feature_setup menu;
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;

int hplus_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE)!=0; }
static u32 status(void) { return hplus_enabled() ? 0xd2u : 0xd1u; }

static void load(void)
{
    __atomic_store_n(&enabled,extension_settings_select(&config)==1,__ATOMIC_RELEASE);
}

static void install(void)
{
    if (hplus_enabled() && !hplus_install()) {
        __atomic_store_n(&enabled,0,__ATOMIC_RELEASE);
        z72_photo_menu_refresh_status(&menu);
    }
}

static u32 save(u32 value)
{
    if (value==(u32)hplus_enabled()) return 0;
    if (value && !hplus_install()) return 1;
    if (!extension_settings_save(&config,value)) return 1;
    __atomic_store_n(&enabled,value,__ATOMIC_RELEASE);
    z72_photo_menu_refresh_status(&menu);
    return 0;
}

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ENABLE_ID+!hplus_enabled());
}
static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}
static u32 on(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(1); }
static u32 off(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(0); }
static const struct setup_switch_menu *prepare(u32 text,u32 *cell,u32 row,z72_open_setup_choice opener)
{
    (void)cell; (void)row;
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,ENABLE_ID,actions,init);
    choice.title[0]=text;
    choice.title[1]=1;
    open_choice=opener;
    return &choice;
}

static const unsigned short *help(u32 language,u32 offset)
{
    (void)offset;
    if (language==1) return u"开启静音拍摄并选择 H+。\n适用于 FX 大尺寸 RAW 或 RAW+JPEG。\n按住快门持续连拍，实际速度随\n曝光、对焦和写卡速度变化。";
    if (language==2) return u"開啟靜音攝影並選擇 H+。\n適用於 FX 大尺寸 RAW 或 RAW+JPEG。\n按住快門持續連拍，實際速度隨\n曝光、對焦和寫卡速度變化。";
    return u"Use silent photography and H+\nwith FX large RAW or RAW+JPEG.\nBurst speed varies with exposure,\nfocus and card write speed.";
}

static const struct z72_feature_setup menu={
    .group=Z72_PHOTO_GROUP,
    .labels={u"Electronic shutter H+ boost",u"电子快门 H+ 提速",u"電子快門 H+ 提速"},
    .open=open,.value=status,.prepare=prepare,.label_count=2,.label=help,.help=1
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_hplus={
    .setup=&menu,.load_settings=load,.install_hooks=install,.observe_shutter=hplus_shutter
};
