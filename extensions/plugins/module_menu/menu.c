/* SPDX-License-Identifier: MIT */
#include "f2_menu.h"
#include "menu_font.h"
#include "modules.h"
#include "setup_switch.h"
#include "value_images.h"
#include "glyphs.h"

typedef z72_u32 u32;
enum { ENABLE_ALL, DISABLE_ALL, MODULE_LIST, ROOT_ROWS, ROWS=ROOT_ROWS+Z72_MODULE_COUNT };
enum { FIRST_ID=0x3c00u, TITLE=1, SAVE_FAILED, NEEDS_AF, FIRST_ACTION, FIRST_MODULE=FIRST_ACTION+ROOT_ROWS };
enum { CHECKED=0xd5u, UNCHECKED=0xd6u };
static struct module_page {
    u32 header[6],title[24],callbacks[5];
} root,checklist;
static struct {
    u32 rows[ROWS][7],maps[ROWS],events[ROWS][ROTATION_EVENTS+1][4];
} items;
static z72_open_setup_choice open_page;
static u32 first_label,root_selected,module_selected;

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const titles[][3]={
        [TITLE]={u"Modules (reinsert battery)",u"功能开关（重新拔插电池后应用）",u"功能開關（重新拔插電池後套用）"},
        [NEEDS_AF]={u"Requires Bird or Aircraft AF",u"需开启 Bird AF 或 Aircraft AF",u"需開啟 Bird AF 或 Aircraft AF"},
        [SAVE_FAILED]={u"Save failed. Check card",u"保存失败，请检查存储卡",u"儲存失敗，請檢查記憶卡"},
        [FIRST_ACTION+ENABLE_ALL]={u"Enable all",u"开启全部",u"開啟全部"},
        [FIRST_ACTION+DISABLE_ALL]={u"Disable all",u"关闭全部",u"關閉全部"},
        [FIRST_ACTION+MODULE_LIST]={u"Feature list",u"功能列表",u"功能列表"}
    };
    if (offset<FIRST_MODULE) return titles[offset][language];
    return z72_module_label(offset-FIRST_MODULE,language);
}

static void root_init(const u32 *page)
{
    setup_switch_page_init(page,root.title[0],FIRST_ID+root_selected);
}

static void checklist_init(const u32 *page)
{
    setup_switch_page_init(page,checklist.title[0],FIRST_ID+ROOT_ROWS+module_selected);
}

static void refresh_checklist(void)
{
    for (u32 i=0;i<Z72_MODULE_COUNT;++i)
        z72_value_image(items.rows[ROOT_ROWS+i],z72_module_enabled_next_boot(i) ? CHECKED : UNCHECKED);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_selected=0;
    root.title[0]=first_label+TITLE;
    return open_page(root.header,root.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return z72_setup_menu_show_child(checklist.header,root.header,root.callbacks);
}

static u32 activate(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    u32 header=Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    const volatile unsigned short *cursor=(const volatile unsigned short *)(ROTATION_PAGE+0x16);
    u32 row=cursor[0]+cursor[1];
    if (header==(u32)root.header && row<ROOT_ROWS) {
        root_selected=row;
        if (row==MODULE_LIST) {
            module_selected=0;
            checklist.title[0]=first_label+FIRST_ACTION+MODULE_LIST;
            refresh_checklist();
            return z72_setup_menu_show_child(root.header,checklist.header,checklist.callbacks);
        }
        root.title[0]=first_label+(z72_modules_set_all_next_boot(row==ENABLE_ALL) ? TITLE : SAVE_FAILED);
        return z72_setup_menu_show_child(root.header,root.header,root.callbacks);
    }
    if (header!=(u32)checklist.header || row>=Z72_MODULE_COUNT) return 1;
    module_selected=row;
    u32 message=!z72_module_available_next_boot(row) ? NEEDS_AF :
                z72_module_toggle_next_boot(row) ? FIRST_ACTION+MODULE_LIST : SAVE_FAILED;
    checklist.title[0]=first_label+message;
    refresh_checklist();
    return z72_setup_menu_show_child(checklist.header,checklist.header,checklist.callbacks);
}

static void prepare_page(struct module_page *page,const struct setup_switch_menu *choice,
                         u32 start,u32 count,void (*init)(const u32 *))
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU;
    u32 layout=start ? stock[1] : 0x1187c510u; /* Native three-row layout for the root. */
    u32 visible=start ? stock[5]&0xffff0000u : ROOT_ROWS<<16;
    page->header[0]=stock[0];
    page->header[1]=layout;
    page->header[2]=(u32)page->title;
    page->header[3]=(u32)&items.rows[start];
    page->header[4]=(u32)&items.maps[start];
    page->header[5]=visible|count;
    for (u32 i=0;i<24;++i) page->title[i]=choice->title[i];
    page->title[1]=1;
    page->callbacks[0]=(u32)init;
    for (u32 i=1;i<5;++i) page->callbacks[i]=choice->callbacks[i];
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *parent=(const u32 *)Z72_SETUP_MENU;
    const z72_menu_callback actions[]={activate,activate};
    struct setup_switch_menu choice;
    setup_switch_prepare(&choice,FIRST_ID,actions,root_init);
    first_label=text;
    open_page=opener;
    prepare_page(&root,&choice,0,ROOT_ROWS,root_init);
    prepare_page(&checklist,&choice,ROOT_ROWS,Z72_MODULE_COUNT,checklist_init);
    for (u32 row=0;row<ROWS;++row) {
        u32 *item=items.rows[row];
        for (u32 i=0;i<7;++i) item[i]=((const u32 *)parent[3])[i];
        item[0]=text+FIRST_ACTION+row;
        item[1]=item[2]=Z72_HELP_NONE;
        item[3]=0;
        item[4]=row<ROOT_ROWS ? 0x1000u : Z72_VALUE_KIND_IMAGE;
        item[5]=row<ROOT_ROWS ? 0xffffu : UNCHECKED;
        item[6]=FIRST_ID+row;
        items.maps[row]=(u32)items.events[row];
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *event=items.events[row][i];
            for (u32 j=0;j<4;++j) event[j]=choice.events[0][i][j];
            if (event[1]==(u32)activate) event[3]=0x430;
            if (row>=ROOT_ROWS &&
                (event[0]==0x256 || event[0]==0x271 || event[0]==0x2cf || event[0]==0x27f)) {
                event[1]=(u32)back;
                event[2]=0;
                event[3]=0x430;
            }
        }
        z72_f2_add_right(items.events[row],ROTATION_EVENTS,(u32)activate,0x430);
    }
    return (struct z72_menu_page){root.header,root.callbacks};
}

static u32 status(void) { return Z72_VALUE_NONE; }
static const unsigned short font_labels[]={
    FIRST_MODULE+Z72_MODULE_ROW_shoulder_countdown,
    FIRST_MODULE+Z72_MODULE_ROW_flexible_color,
    FIRST_MODULE+Z72_MODULE_ROW_film_simulation,
    FIRST_MODULE+Z72_MODULE_ROW_skin_softening,
    FIRST_MODULE+Z72_MODULE_ROW_date_stamp,
    FIRST_MODULE+Z72_MODULE_ROW_afc_tracking,
    FIRST_MODULE+Z72_MODULE_ROW_subject_tracking,
    FIRST_MODULE+Z72_MODULE_ROW_screenshots,
    FIRST_MODULE+Z72_MODULE_ROW_subject_boxes,
    FIRST_MODULE+Z72_MODULE_ROW_inverted_playback,
    FIRST_MODULE+Z72_MODULE_ROW_browser_gallery,
};
static const struct z72_menu_font font={
    module_glyphs,sizeof(module_glyphs)/sizeof(*module_glyphs),
    font_labels,sizeof(font_labels)/sizeof(*font_labels)
};
static const struct z72_feature_setup setup={
    .group=Z72_SETUP_BOTTOM_GROUP,.labels={u"Feature modules",u"功能开关",u"功能開關"},
    .label_count=FIRST_MODULE+Z72_MODULE_COUNT,.label=label,.menu_font=&font,
    .open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Choose which extensions load at\nstartup. Turn the camera off and\nreinsert the battery to apply\nchanges.",
        u"选择开机时加载的扩展功能。\n保存后关机并重新装入电池，\n即可应用更改。",
        u"選擇開機時載入的擴充功能。\n儲存後關機並重新裝入電池，\n即可套用變更。",
    }
};
__attribute__((visibility("hidden"))) const struct z72_feature z72_module_menu={.setup=&setup};
