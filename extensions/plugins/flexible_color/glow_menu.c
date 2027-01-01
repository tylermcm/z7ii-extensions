/* SPDX-License-Identifier: MIT */
#include "f2_menu.h"
#include "extension_settings.h"
#include "menu_font.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"
#include "jpeg_pipeline.h"
#include "services.h"
#include "../live_lut/glow_settings.h"
#include "glow_glyphs.h"

typedef z72_u32 u32;
enum { TITLE, MODE, STRENGTH, OFF, BLACK, WHITE, WEAK, MEDIUM, STRONG,
       MODE_BLACK, MODE_WHITE, NOTICE, COMBINED_NOTICE, LABEL_COUNT };
enum { ROOT_ID=0x36e4u, MODE_ID=0x36e6u, STRENGTH_ID=0x36e9u };

struct glow_page {
    u32 header[6],title[24],rows[3][7],maps[3],callbacks[5];
    u32 events[ROTATION_EVENTS+1][4];
};
static struct glow_page root,mode_page,strength_page;
static u32 root_layout[4],first_label,root_focus;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup glow_menu;

static int valid_mode(u32 value) { return value<=GLOW_WHITE; }
static int valid_strength(u32 value) { return value>=GLOW_WEAK && value<=GLOW_STRONG; }
static struct extension_settings_file mode_config=Z72_EXTENSION_SETTINGS("FILMGLOW",0x31574c47u,valid_mode);
static struct extension_settings_file strength_config=Z72_EXTENSION_SETTINGS("GLOWLV",0x314c5747u,valid_strength);

static void load_settings(void)
{
    int mode=extension_settings_select(&mode_config);
    int strength=extension_settings_select(&strength_config);
    full_set_glow_mode(mode<0 ? GLOW_OFF : (u32)mode);
    full_set_glow_strength(strength<0 ? GLOW_MEDIUM : (u32)strength);
}

static u32 notice_label(int combined)
{
    return first_label ? first_label+(combined ? COMBINED_NOTICE : NOTICE) : 0;
}

static u32 status(void) { return full_glow_mode() ? Z72_VALUE_ON : Z72_VALUE_OFF; }

static void refresh_root(void)
{
    static const unsigned char mode_label[]={MODE,MODE_BLACK,MODE_WHITE};
    root.rows[0][0]=first_label+mode_label[full_glow_mode()];
    z72_value_image(root.rows[0],status());
    z72_value_image(root.rows[1],z72_value_digit(full_glow_strength()));
}

static void init_root(const u32 *page)
{
    if(Z72_SWITCH_CALL(0x1063bf77u,u32,void)()!=1)
        Z72_SWITCH_CALL(0x10638983u,void,const u32 *,u32)(page,ROOT_ID+root_focus);
}

static void init_mode(const u32 *page)
{
    setup_switch_page_init(page,first_label+MODE,MODE_ID+full_glow_mode());
}

static void init_strength(const u32 *page)
{
    setup_switch_page_init(page,first_label+STRENGTH,STRENGTH_ID+full_glow_strength()-GLOW_WEAK);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=0;
    refresh_root();
    return open_choice(root.header,root.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    const u32 *current=(const void *)Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    return z72_setup_menu_show_child(current,root.header,root.callbacks);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if(Z72_SWITCH_CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE) return 1;
    const volatile unsigned short *cursor=(const void *)(ROTATION_PAGE+0x16);
    u32 row=cursor[0]+cursor[1];
    u32 header=Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    if(header==(u32)root.header && row<2u) {
        root_focus=row;
        const struct glow_page *page=row ? &strength_page : &mode_page;
        return z72_setup_menu_show_child(root.header,page->header,page->callbacks);
    }
    if(row>=3u) return 1;
    if(header==(u32)mode_page.header) {
        if(row!=full_glow_mode()) {
            if(row && !full_grain_ready()) return 1;
            if(!extension_settings_save(&mode_config,row)) return 1;
            full_set_glow_mode(row);
            z72_photo_menu_refresh_status(&glow_menu);
        }
    } else if(header==(u32)strength_page.header) {
        u32 strength=GLOW_WEAK+row;
        if(strength!=full_glow_strength()) {
            if(!extension_settings_save(&strength_config,strength)) return 1;
            full_set_glow_strength(strength);
        }
    } else return 1;
    full_update_grain();
    refresh_root();
    return back(0,0,0,0);
}

static void bind(struct glow_page *page,u32 id,u32 title,u32 first,void (*init)(const u32 *))
{
    const u32 *choice=(const void *)0xb18545fcu;
    int child=page!=&root;
    const u32 *stock=child ? choice : (const void *)Z72_SETUP_MENU;
    u32 rows=child ? 3u : 2u;
    void (*copy)(void *,const void *,u32)=Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32);
    copy(page->header,stock,sizeof(page->header));
    copy(page->title,(const void *)choice[2],sizeof(page->title));
    copy(page->callbacks,(const void *)0x10969c14u,sizeof(page->callbacks));
    copy(page->events,(const void *)Z72_SWITCH_WORD(choice[4]),ROTATION_EVENTS*sizeof(page->events[0]));
    page->title[0]=first_label+title;
    page->title[1]=1;
    page->header[1]=child ? 0x1187c510u : (u32)root_layout;
    page->header[2]=(u32)page->title;
    page->header[3]=(u32)page->rows;
    page->header[4]=(u32)page->maps;
    page->header[5]=(rows<<16)|rows;
    page->callbacks[0]=(u32)init;
    for(u32 i=0;i<rows;++i) {
        u32 *item=page->rows[i];
        copy(item,(const void *)stock[3],sizeof(page->rows[0]));
        item[0]=first_label+first+i;
        item[1]=item[2]=item[5]=0xffffu;
        item[3]=0;
        item[4]=0x1000u;
        item[6]=id+i;
        page->maps[i]=(u32)page->events;
    }
    for(u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *event=page->events[i];
        switch(event[0]) {
        case 0x257: case 0x25c: case 0x27d:
            event[1]=(u32)pick; event[2]=0; event[3]=0x430u;
            break;
        case 0x252:
            event[1]=event[2]=0; event[3]=0x430u;
            break;
        case 0x256: case 0x271: case 0x2cf: case 0x27f:
            event[1]=child ? (u32)back : 0; event[2]=0; event[3]=child ? 0x430u : 0x431u;
            break;
        }
    }
    z72_f2_add_right(page->events,ROTATION_EVENTS,(u32)pick,0x430u);
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *setup=(const void *)Z72_SETUP_MENU;
    first_label=text;
    open_choice=opener;
    Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32)(root_layout,(const void *)setup[1],sizeof(root_layout));
    root_layout[0]=2;
    bind(&root,ROOT_ID,TITLE,MODE,init_root);
    bind(&mode_page,MODE_ID,MODE,OFF,init_mode);
    bind(&strength_page,STRENGTH_ID,STRENGTH,WEAK,init_strength);
    refresh_root();
    return (struct z72_menu_page){root.header,root.callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Soft glow",u"Mode",u"Strength",u"Off",u"Black mist",u"White mist",u"Weak",u"Medium",u"Strong",
         u"Mode (Black mist)",u"Mode (White mist)",u"Applying soft glow...",u"3D LUT + soft glow..."},
        {u"柔光",u"模式",u"强度",u"关闭",u"黑柔",u"白柔",u"弱",u"中",u"强",
         u"模式（黑柔）",u"模式（白柔）",u"柔光中...",u"3D LUT + 柔光中..."},
        {u"柔光",u"模式",u"強度",u"關閉",u"黑柔",u"白柔",u"弱",u"中",u"強",
         u"模式（黑柔）",u"模式（白柔）",u"柔光中...",u"3D LUT + 柔光中..."}
    };
    return labels[language][offset];
}

static const unsigned short font_labels[]={TITLE,MODE,STRENGTH,OFF,BLACK,WHITE,WEAK,MEDIUM,STRONG,
                                          MODE_BLACK,MODE_WHITE,NOTICE,COMBINED_NOTICE};
static const struct z72_menu_font font={
    glow_glyphs,sizeof(glow_glyphs)/sizeof(*glow_glyphs),font_labels,sizeof(font_labels)/sizeof(*font_labels)
};

static const struct z72_feature_setup glow_menu={
    .group=Z72_PHOTO_GROUP,.menu_font=&font,.label_count=LABEL_COUNT,.label=label,
    .open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Apply black or white mist to JPEGs.\nWorks with 3D LUTs and film grain.\nContinuous release switches to\nsingle frame. Self-timer takes\none shot per countdown.",
        u"为 JPEG 添加黑柔或白柔。可与\n3D LUT 和胶片颗粒叠加。开启后不\n能连拍，自拍每次倒计时只拍一张。",
        u"為 JPEG 加上黑柔或白柔。可與\n3D LUT 和底片顆粒疊加。啟用後無\n法連拍，自拍每次倒數只拍一張。",
    }
};

static void register_services(struct z72_services *services)
{
    services->glow_label=notice_label;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_soft_glow={
    .register_services=register_services,
    .setup=&glow_menu,.load_settings=load_settings,
};
