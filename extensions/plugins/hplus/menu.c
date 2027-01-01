/* SPDX-License-Identifier: MIT */
#include "hplus.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "menu_help.h"
#include "setup_switch.h"
#include "value_images.h"

typedef z72_u32 u32;
enum { ROOT_ID=0x3840u, CHOICE_ID=ROOT_ID+HPLUS_TYPES };
enum { FIRST_TITLE=1, HELP=FIRST_TITLE+HPLUS_TYPES };
static u32 settings[HPLUS_TYPES],editing;
static struct {
    u32 header[6],title[24],rows[HPLUS_TYPES][7],maps[HPLUS_TYPES];
    u32 events[HPLUS_TYPES][ROTATION_EVENTS+1][4],callbacks[5];
} root;
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;

static int valid(u32 value) { return value<=1; }

/* Preserve the original silent setting. The other two switches default to off. */
static struct extension_settings_file config[HPLUS_TYPES]={
    [HPLUS_MECHANICAL]=Z72_EXTENSION_SETTINGS("HPLUSM",0x314d5048u,valid),
    [HPLUS_FRONT_CURTAIN]=Z72_EXTENSION_SETTINGS("HPLUSF",0x31465048u,valid),
    [HPLUS_SILENT]=Z72_EXTENSION_SETTINGS("HPLUS",0x31504c48u,valid)
};

int hplus_enabled(u32 type)
{
    return type<HPLUS_TYPES && __atomic_load_n(&settings[type],__ATOMIC_ACQUIRE);
}

static void load(void)
{
    for (u32 i=0;i<HPLUS_TYPES;++i)
        __atomic_store_n(&settings[i],extension_settings_select(&config[i])==1,__ATOMIC_RELEASE);
}

static void refresh(void)
{
    for (u32 i=0;i<HPLUS_TYPES;++i)
        z72_value_image(root.rows[i],hplus_enabled(i) ? Z72_VALUE_ON : Z72_VALUE_OFF);
}

static void install(void)
{
    if ((hplus_enabled(HPLUS_SILENT) || hplus_enabled(HPLUS_MECHANICAL) ||
         hplus_enabled(HPLUS_FRONT_CURTAIN)) && !hplus_install()) {
        for (u32 i=0;i<HPLUS_TYPES;++i) __atomic_store_n(&settings[i],0,__ATOMIC_RELEASE);
        refresh();
    }
}

static void root_init(const u32 *page)
{
    setup_switch_page_init(page,root.title[0],ROOT_ID+editing);
}

static void choice_init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],CHOICE_ID+!hplus_enabled(editing));
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    editing=0;
    refresh();
    return open_page(root.header,root.callbacks);
}

static u32 edit(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (Z72_SWITCH_WORD(ROTATION_PAGE+0x28)!=(u32)root.header) return 1;
    const volatile unsigned short *cursor=(const volatile unsigned short *)(ROTATION_PAGE+0x16);
    u32 row=cursor[0]+cursor[1];
    if (row>=(root.header[5]&0xffffu)) return 1;
    editing=row;
    choice.title[0]=root.rows[row][0];
    return z72_setup_menu_show_child(root.header,choice.header,choice.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    refresh();
    return z72_setup_menu_show_child(choice.header,root.header,root.callbacks);
}

static u32 save(u32 enabled)
{
    if (Z72_SWITCH_WORD(ROTATION_PAGE+0x28)!=(u32)choice.header) return 1;
    if (enabled!=(u32)hplus_enabled(editing)) {
        if (enabled && !hplus_install()) return 1;
        if (!extension_settings_save(&config[editing],enabled)) return 1;
        __atomic_store_n(&settings[editing],enabled,__ATOMIC_RELEASE);
    }
    return back(0,0,0,0);
}

static u32 on(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; return save(1); }

static u32 off(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; return save(0); }

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *list=(const u32 *)Z72_SETUP_MENU;
    const z72_menu_callback actions[]={on,off};
    open_page=opener;
    setup_switch_prepare(&choice,CHOICE_ID,actions,choice_init);
    choice.title[1]=1;
    root.header[0]=list[0];
    root.header[1]=list[1];
    root.header[2]=(u32)root.title;
    root.header[3]=(u32)root.rows;
    root.header[4]=(u32)root.maps;
    root.header[5]=(list[5]&0xffff0000u)|HPLUS_TYPES;
    for (u32 i=0;i<24;++i) root.title[i]=choice.title[i];
    root.title[0]=text;
    root.callbacks[0]=(u32)root_init;
    for (u32 i=1;i<5;++i) root.callbacks[i]=choice.callbacks[i];

    for (u32 row=0;row<HPLUS_TYPES;++row) {
        u32 *item=root.rows[row];
        for (u32 i=0;i<7;++i) item[i]=((const u32 *)list[3])[i];
        item[0]=text+FIRST_TITLE+row;
        item[1]=item[2]=Z72_HELP_NONE;
        item[6]=ROOT_ID+row;
        root.maps[row]=(u32)root.events[row];
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *event=root.events[row][i];
            for (u32 j=0;j<4;++j) event[j]=choice.events[0][i][j];
            if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d) {
                event[1]=(u32)edit;
                event[3]=0x430;
            }
        }

        z72_f2_add_right(root.events[row],ROTATION_EVENTS,(u32)edit,0x430);
    }
    for (u32 row=0;row<2;++row) {
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *event=choice.events[row][i];
            u32 code=event[0];
            if (code==0x257 || code==0x25c || code==0x27d) event[3]=0x430;
            if (code==0x256 || code==0x271 || code==0x2cf || code==0x27f) {
                event[1]=(u32)back;
                event[2]=0;
                event[3]=0x430;
            }
        }
    }
    refresh();
    return (struct z72_menu_page){root.header,root.callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const titles[HPLUS_TYPES][3]={
        [HPLUS_MECHANICAL]={u"Mechanical shutter",u"机械快门",u"機械快門"},
        [HPLUS_FRONT_CURTAIN]={u"Electronic front-curtain",u"电子前帘快门",u"電子前簾快門"},
        [HPLUS_SILENT]={u"Electronic shutter (silent)",u"电子快门（静音拍摄）",u"電子快門（靜音攝影）"}
    };
    if (language>=3) language=0;
    if (offset>=FIRST_TITLE && offset<HELP) return titles[offset-FIRST_TITLE][language];
    if (language==1) return u"选择要提速的快门类型。\n使用 H+ 连拍时生效。\n自动模式按实际快门类型选择。\n曝光、对焦和缓冲余量会影响速度。";
    if (language==2) return u"選擇要提速的快門類型。\n使用 H+ 連拍時生效。\n自動模式依實際快門類型選擇。\n曝光、對焦和緩衝餘量會影響速度。";
    return u"Choose which shutters to boost in H+.\nAuto uses the active shutter type.\nExposure, AF and available buffers\ncan affect burst speed.";
}

static u32 status(void) { return Z72_VALUE_NONE; }
static const struct z72_feature_setup menu={
    .group=Z72_PHOTO_GROUP,.labels={u"H+ speed boost",u"H+ 提速",u"H+ 提速"},
    .label_count=HELP+1,.label=label,.help=HELP,
    .open=open,.value=status,.bind_page=bind_page
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_hplus={
    .setup=&menu,.load_settings=load,.install_hooks=install,.observe_shutter=hplus_shutter,
    .diagnostics=&hplus_diagnostics
};
