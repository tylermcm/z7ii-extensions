/* SPDX-License-Identifier: MIT */
#include "f2_menu.h"
#include "menu_font.h"
#include "setup_switch.h"
#include "value_images.h"
#include "../burst_playback/burst.h"
#include "../lcd_hold/lcd_hold.h"
#include "../menu_scroll/menu_scroll.h"
#include "../menu_scroll/title_glyphs.h"
#include "../release_mode/settings.h"

typedef z72_u32 u32;
/* Double-press ISO, Auto rotate info and Control panel battery % have rows of
 * their own beside Nikon's items (menu_placement.c), so they are not here. */
enum { ANIMATION=LCD_OPTIONS, RELEASE_AUTO, BURST_PLAYBACK, ROWS };
enum { VISIBLE_ROWS=ROWS<8 ? ROWS : 8 }; /* Setup shows eight rows. */
enum { ROOT_ID=0x3810u, CHOICE_ID=ROOT_ID+ROWS };
enum { FIRST_TITLE=1, FIRST_HELP=FIRST_TITLE+ROWS, LABEL_COUNT=FIRST_HELP+LCD_OPTIONS };
static struct {
    u32 header[6],layout[4],title[24],rows[ROWS][7],maps[ROWS];
    u32 events[ROWS][ROTATION_EVENTS+1][4],callbacks[5];
} root;
static struct setup_switch_menu choice;
static z72_open_setup_choice open_page;
static u32 editing;

static u32 selected(u32 row)
{
    switch (row) {
    case ANIMATION: return menu_scroll_enabled();
    case RELEASE_AUTO: return release_auto_apply_enabled();
    case BURST_PLAYBACK: return burst_playback_enabled();
    default: return (lcd_hold_settings()>>row)&1u;
    }
}

static void refresh(void)
{
    for (u32 row=0;row<ROWS;++row)
        z72_value_image(root.rows[row],selected(row) ? Z72_VALUE_ON : Z72_VALUE_OFF);
}

static void root_init(const u32 *page)
{
    setup_switch_page_init(page,root.title[0],ROOT_ID+editing);
}

static void choice_init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],CHOICE_ID+!selected(editing));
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
    if (row>=ROWS) return 1;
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
    int saved;
    switch (editing) {
    case ANIMATION: saved=menu_scroll_save(enabled); break;
    case RELEASE_AUTO: saved=release_auto_apply_save(enabled); break;
    case BURST_PLAYBACK: saved=burst_playback_set_enabled(enabled); break;
    default: saved=lcd_hold_save(editing,enabled); break;
    }
    return saved ? back(0,0,0,0) : 1;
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
    /* Setup's list with its value column, cut to this list's rows. The low
     * half of header[5] holds the full list count for native scrolling. */
    for (u32 i=0;i<4;++i) root.layout[i]=((const u32 *)list[1])[i];
    root.layout[0]=VISIBLE_ROWS;
    root.header[0]=list[0];
    root.header[1]=(u32)root.layout;
    root.header[2]=(u32)root.title;
    root.header[3]=(u32)root.rows;
    root.header[4]=(u32)root.maps;
    root.header[5]=(VISIBLE_ROWS<<16)|ROWS;
    for (u32 i=0;i<24;++i) root.title[i]=choice.title[i];
    root.title[0]=text;
    root.callbacks[0]=(u32)root_init;
    for (u32 i=1;i<5;++i) root.callbacks[i]=choice.callbacks[i];

    for (u32 row=0;row<ROWS;++row) {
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
        if (row<LCD_OPTIONS)
            z72_menu_root_help(item,root.events[row],ROTATION_EVENTS,text+FIRST_HELP+row,item[0]);
        z72_f2_add_right(root.events[row],ROTATION_EVENTS,(u32)edit,0x430);
    }
    for (u32 row=0;row<2;++row) {
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *event=choice.events[row][i];
            u32 code=event[0];
            if (code==0x257 || code==0x25c || code==0x27d) event[3]=0x430;
            if (code==0x256 || code==0x271 || code==0x2cf) {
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
    static const unsigned short *const titles[ROWS][3]={
        [LCD_PLAYBACK]={u"Keep playback on LCD",u"播放时保持 LCD 显示",u"重播時保持 LCD 顯示"},
        [LCD_MENUS]={u"Keep menus on LCD",u"菜单中保持 LCD 显示",u"選單中保持 LCD 顯示"},
        [EVF_KEEP_ON]={u"Keep EVF on",u"保持取景器开启",u"保持觀景器開啟"},
        [ANIMATION]={u"Elegant animation",u"优雅动画",u"優雅動畫"},
        [RELEASE_AUTO]={u"Auto apply release mode",u"释放模式自动确认",u"快門釋放模式自動確認"},
        [BURST_PLAYBACK]={u"Burst playback",u"连拍分组回放",u"連拍分組重播"}
    };
    static const unsigned short *const help[LCD_OPTIONS][3]={
        [LCD_PLAYBACK]={
            u"With Automatic display switch,\n"
            u"photos and movies stay on the LCD\n"
            u"if you cover the eye sensor during\n"
            u"playback. Image review after\n"
            u"shooting is unaffected.",
            u"使用“自动显示开关”时，\n"
            u"在显示屏上播放照片或视频\n"
            u"不会自动切换至取景器。\n"
            u"不影响拍摄后的图像查看。",
            u"使用「自動顯示切換」時，\n"
            u"在螢幕上重播相片或短片\n"
            u"不會自動切換至觀景器。\n"
            u"不影響拍攝後的影像重看。"
        },
        [LCD_MENUS]={
            u"With Automatic display switch,\n"
            u"menus opened on the LCD stay\n"
            u"there if you cover the eye sensor.\n"
            u"The i menu and live view are\n"
            u"unaffected.",
            u"使用“自动显示开关”时，\n"
            u"在显示屏上打开的菜单\n"
            u"不会自动切换至取景器。\n"
            u"不影响 i 菜单和实时取景。",
            u"使用「自動顯示切換」時，\n"
            u"在螢幕上開啟的選單\n"
            u"不會自動切換至觀景器。\n"
            u"不影響 i 選單和實時顯示。"
        },
        [EVF_KEEP_ON]={
            u"In EVF-only mode, the EVF stays\n"
            u"on even if the eye sensor is clear.\n"
            u"The normal timeout still applies.",
            u"在“仅取景器”模式下，\n"
            u"即使眼感应器未检测到眼部，\n"
            u"取景器也会保持开启。\n"
            u"超过设定时间后自动关闭。",
            u"在「僅限觀景器」模式下，\n"
            u"即使眼感應器未偵測到眼部，\n"
            u"觀景器也會保持開啟。\n"
            u"超過設定時間後自動關閉。"
        }
    };
    return offset<FIRST_HELP ? titles[offset-FIRST_TITLE][language] : help[offset-FIRST_HELP][language];
}

static u32 status(void) { return Z72_VALUE_NONE; }
static const unsigned char styles[LABEL_COUNT]={
    [FIRST_HELP+LCD_PLAYBACK]=Z72_LABEL_STYLE_HELP,
    [FIRST_HELP+LCD_MENUS]=Z72_LABEL_STYLE_HELP,
    [FIRST_HELP+EVF_KEEP_ON]=Z72_LABEL_STYLE_HELP
};
static const unsigned short font_labels[]={FIRST_TITLE+ANIMATION};
static const struct z72_menu_font font={
    animation_glyphs,sizeof(animation_glyphs)/sizeof(*animation_glyphs),font_labels,1
};
static const struct z72_feature_setup setup={
    .group=Z72_SETUP_GROUP,.labels={u"Operation improvements",u"操作改进",u"操作改進"},
    .label_count=LABEL_COUNT,.label=label,.label_styles=styles,.menu_font=&font,
    .open=open,.value=status,.bind_page=bind_page
};
__attribute__((visibility("hidden"))) const struct z72_feature z72_operation_improvements={
    .setup=&setup,.load_settings=lcd_hold_restore,
    .install_hooks=lcd_hold_install_saved,.update_live=lcd_hold_install_saved
};
