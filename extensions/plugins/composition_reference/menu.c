/* SPDX-License-Identifier: MIT */
#include "reference.h"
#include "setup_switch.h"
#include "value_images.h"
#include "value_pictures.h"

#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL Z72_SWITCH_CALL

enum { ROOT, OPACITY, BUTTON, BOOT, GRID, VIEWS };
enum { ROOT_ID=0x2dc0u, OPACITY_ID=0x2dd0u, BOOT_ID=0x2de0u, BUTTON_ID=0x2f2au };
enum { IMAGE_TEXT_SLOT=277u, OPACITY_TEXT_SLOT, ROOT_ROWS=3, OPACITY_VISIBLE=7 };

static struct {
    u32 header[6],title[32],rows[REFERENCE_OPACITIES][7],maps[REFERENCE_OPACITIES];
    u32 events[REFERENCE_OPACITIES][ROTATION_EVENTS+1][4],callbacks[5];
} lists[BOOT];
static struct setup_switch_menu boot;
static struct z72_menu_page pages[VIEWS];
static u32 opacity_layout[4],view,root_row,button,first_label;
static z72_open_setup_choice open_page;

static const unsigned char opacity_order[]={0,5,1,6,7,2,8,9,3,10,11,4};
#define VALUES u"1",u"2",u"3",u"4",u"5",u"6",u"10%",u"25%",u"50%",u"75%",u"100%", \
    u"20%",u"30%",u"40%",u"60%",u"70%",u"80%",u"90%"
static const unsigned short *const labels[][REFERENCE_LABELS]={
    {u"Composition reference",u"Reference image",u"Opacity",u"Enable at startup",
     u"Press to toggle",u"Show while held",u"Reference image unavailable",u"OK Select",VALUES},
    {u"构图辅助",u"参考图片",u"不透明度",u"开机自动开启",
     u"按一下切换",u"按住显示",u"参考图片不可用",u"OK 选定",VALUES},
    {u"構圖輔助",u"參考圖片",u"不透明度",u"開機自動開啟",
     u"按一下切換",u"按住顯示",u"參考圖片無法使用",u"OK 選定",VALUES}
};
#undef VALUES

/* Help text for the ? key, with Nikon-style explicit line breaks. */
static const unsigned short *const help_text[][1]={
    {
        u"Shows a reference image over photo\n"
        u"live view to help you line up the\n"
        u"subject or frame edges. Pictures are\n"
        u"recorded without it.\n"
        u"Choose the image and its opacity\n"
        u"here. To show or hide it, assign\n"
        u"Composition reference to a button in\n"
        u"f2 Custom controls, or turn on Enable\n"
        u"at startup.",
    },
    {
        u"在照片取景画面上叠加显示参考图\n"
        u"片，帮助对齐主体或画面边缘。拍\n"
        u"摄的照片中不包含参考图片。\n"
        u"在此选择图片和不透明度。要显示\n"
        u"或隐藏参考图片，请在f2自定义控\n"
        u"制中为按钮指定构图辅助，或开启\n"
        u"开机自动开启。",
    },
    {
        u"在照片取景畫面上疊加顯示參考圖\n"
        u"片，協助對準主體或畫面邊緣。拍\n"
        u"攝的照片中不包含參考圖片。\n"
        u"在此選擇圖片和不透明度。若要顯\n"
        u"示或隱藏參考圖片，請在f2自訂控\n"
        u"制中為按鍵指定構圖輔助，或開啟\n"
        u"開機自動開啟。",
    },
};

static const unsigned short *label(u32 language,u32 offset) { return labels[language][offset]; }
/* The root row's help follows the shared table (feature label REFERENCE_LABELS). */
static const unsigned short *resource(u32 language,u32 offset)
{
    return offset+1<REFERENCE_LABELS ? label(language,offset+1) : help_text[language][0];
}

static void bind_resources(u32 first,u32 first_icon)
{
    (void)first_icon;
    first_label=first-1;
    composition_action.title=first_label;
}

const struct z72_menu_resources composition_resources={
    .labels=REFERENCE_LABELS,.label=resource,.bind=bind_resources
};

/* Nikon's picture, or one composed from its letters; else the text slot. */
static void text_status(u32 row,u32 slot,u32 image,const char *text)
{
    u32 *item=lists[ROOT].rows[row];
    if (image) z72_value_image(item,image);
    else if (text && WORD(0xb20287b8u+12*slot)) {
        CALL(0x10636a07u,void,const char *,u32,u32)(text,slot,2);
        item[4]=0x1009;
        item[5]=slot;
    } else z72_value_image(item,Z72_VALUE_NONE);
}

static void refresh_root(void)
{
    static const char *const ratings[]={"10%","25%","50%","75%","100%","20%",
                                        "30%","40%","60%","70%","80%","90%"};
    static const unsigned char pictures[]={Z72_PICTURE_10_PERCENT,Z72_PICTURE_25_PERCENT,0,Z72_PICTURE_75_PERCENT,0,
        Z72_PICTURE_20_PERCENT,Z72_PICTURE_30_PERCENT,Z72_PICTURE_40_PERCENT,Z72_PICTURE_60_PERCENT,
        Z72_PICTURE_70_PERCENT,Z72_PICTURE_80_PERCENT,Z72_PICTURE_90_PERCENT};
    u32 options=composition_options(),opacity=composition_opacity(options);
    text_status(0,IMAGE_TEXT_SLOT,z72_value_digit(composition_slot(options)+1u),0);
    text_status(1,OPACITY_TEXT_SLOT,opacity==2u ? Z72_VALUE_50_PERCENT : opacity==4u ? Z72_VALUE_100_PERCENT :
                                    z72_value_picture_id(pictures[opacity]),ratings[opacity]);
    lists[ROOT].rows[2][5]=options&REFERENCE_BOOT ? 0xd2u : 0xd1u;
}

static u32 show(u32 next)
{
    u32 previous=view;
    if (next==ROOT) refresh_root();
    view=next;
    u32 result=z72_setup_menu_show_child(pages[previous].header,pages[next].header,pages[next].callbacks);
    if (result) view=previous;
    return result;
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    view=ROOT;
    root_row=0;
    refresh_root();
    return open_page(pages[ROOT].header,pages[ROOT].callbacks);
}

u32 composition_picker_done(void) { return view==GRID ? show(ROOT) : 1; }

void composition_picker_select(u32 slot)
{
    if (view==GRID && composition_select_image(slot)) show(ROOT);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return show(ROOT);
}

static u32 target(u32 key)
{
    u32 options=composition_options();
    return composition_button(options)==key+1 ? 1u+!!(options&REFERENCE_HOLD) : 0;
}

static int save_target(u32 key,u32 selected)
{
    u32 previous=composition_options();
    if (key>=Z72_F2_BUTTONS || selected>2) return 0;
    if (!selected && composition_button(previous)!=key+1) return 1;
    u32 updated=previous&~(u32)(REFERENCE_BUTTON_MASK|REFERENCE_HOLD);
    if (selected) updated|=composition_button_bits(key+1)|(selected==2 ? REFERENCE_HOLD : 0);
    return composition_save_binding(updated);
}

static void focus(const u32 *page,u32 id)
{
    if (CALL(0x1063bf77u,u32,void)()!=1) CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void page_init(const u32 *page)
{
    u32 header=page[10];
    if (header==(u32)lists[ROOT].header) focus(page,ROOT_ID+root_row);
    else if (header==(u32)lists[OPACITY].header) {
        u32 opacity=composition_opacity(composition_options());
        u32 row=0;
        while (opacity_order[row]!=opacity) ++row;
        focus(page,OPACITY_ID+row);
    } else if (header==(u32)lists[BUTTON].header) focus(page,BUTTON_ID+(target(button)==2));
}

static void boot_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+REFERENCE_BOOT_TITLE,
                           BOOT_ID+!(composition_options()&REFERENCE_BOOT));
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE) return 1;
    u32 row=HALF(page+0x16)+HALF(page+0x18),header=WORD(page+0x28);
    if (header==(u32)lists[ROOT].header && row<ROOT_ROWS) {
        root_row=row;
        if (row) return show(row==1 ? OPACITY : BOOT);
        return composition_picker_load() ? show(GRID) : 1;
    }
    if (header==(u32)lists[OPACITY].header && row<REFERENCE_OPACITIES) {
        if (!composition_select_opacity(opacity_order[row])) return 1;
        return show(ROOT);
    }
    if (header==(u32)lists[BUTTON].header && row<2) {
        u32 previous=composition_options();
        if (!z72_f2_assign(&composition_action,button,row+1,a,b,c,d)) {
            /* A failed native assignment can also have displaced a binding
             * on a different key within this feature's single-setting word. */
            if (composition_options()!=previous) composition_save_binding(previous);
            return 1;
        }
        composition_load_selected();
        return 0;
    }
    return 1;
}

static u32 choose_boot(int enabled)
{
    if (view!=BOOT || WORD(ROTATION_PAGE+0x28)!=(u32)boot.header) return 1;
    u32 next=(composition_options()&~(u32)REFERENCE_BOOT)|(enabled ? REFERENCE_BOOT : 0);
    if (!composition_save(next)) return 1;
    composition_set_boot(enabled);
    return show(ROOT);
}

static u32 enable_boot(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d;return choose_boot(1); }
static u32 disable_boot(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d;return choose_boot(0); }

static void prepare_list(u32 page,u32 id,u32 count,u32 visible)
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU,*choice=(const u32 *)0xb18545fcu;
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    u32 *header=lists[page].header,*title=lists[page].title;
    for (u32 i=0;i<6;++i) header[i]=stock[i];
    for (u32 i=0;i<24;++i) title[i]=WORD(choice[2]+4*i);
    title[0]=first_label;
    title[1]=1;
    if (page==OPACITY) {
        const u32 *subtitle=(const u32 *)WORD(0xb18512e4u+8);
        for (u32 i=0;i<8;++i) {
            title[8+i]=subtitle[8+i];
            title[16+i]=subtitle[24+i];
        }
        title[8]=first_label+REFERENCE_OPACITY;
        title[9]=1;
        opacity_layout[0]=OPACITY_VISIBLE;
        for (u32 i=1;i<4;++i) opacity_layout[i]=WORD(stock[1]+4*i)+8;
        header[1]=(u32)opacity_layout;
    } else if (page==BUTTON) header[1]=choice[1];
    header[2]=(u32)title;
    header[3]=(u32)lists[page].rows;
    header[4]=(u32)lists[page].maps;
    header[5]=(visible<<16)|count;
    for (u32 row=0;row<count;++row) {
        u32 *item=lists[page].rows[row];
        u32 text=page==ROOT ? REFERENCE_IMAGE+row :
            page==OPACITY ? REFERENCE_PERCENT+opacity_order[row] : REFERENCE_TOGGLE+row;
        for (u32 i=0;i<7;++i) item[i]=WORD(stock[3]+4*i);
        item[0]=first_label+text;
        item[1]=item[2]=0xffffu;
        item[4]=page==ROOT ? 0x1001 : 0x1000;
        item[5]=page==ROOT ? 0xd7u : 0xffffu;
        item[6]=id+row;
        u32 destination=page==BUTTON ? 0x431 : 0x430;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=lists[page].events[row][i];
            for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
            u32 code=entry[0];
            if (code==0x257 || code==0x25c || code==0x27d || (page!=BUTTON && code==0x252)) {
                entry[1]=(u32)pick; entry[2]=0; entry[3]=destination;
            } else if (page==OPACITY && (code==0x256 || code==0x271 || code==0x2cf || code==0x27f)) {
                entry[1]=(u32)back; entry[2]=0; entry[3]=0x430;
            } else if (page==BUTTON && (code==0x252 || code==0x27f)) {
                entry[1]=entry[2]=0; entry[3]=0x430;
            }
        }
        z72_f2_add_right(lists[page].events[row],ROTATION_EVENTS,(u32)pick,destination);
        lists[page].maps[row]=(u32)lists[page].events[row];
    }
    for (u32 i=1;i<5;++i) lists[page].callbacks[i]=WORD(0x10969c14u+i*4);
    lists[page].callbacks[0]=(u32)page_init;
    pages[page]=(struct z72_menu_page){header,lists[page].callbacks};
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    first_label=text;
    open_page=opener;
    prepare_list(ROOT,ROOT_ID,ROOT_ROWS,ROOT_ROWS);
    prepare_list(OPACITY,OPACITY_ID,REFERENCE_OPACITIES,OPACITY_VISIBLE);
    pages[GRID]=composition_picker_prepare(first_label);
    const z72_menu_callback actions[]={enable_boot,disable_boot};
    setup_switch_prepare(&boot,BOOT_ID,actions,boot_init);
    boot.title[0]=first_label+REFERENCE_BOOT_TITLE;
    boot.title[1]=1;
    for (u32 row=0;row<2;++row)
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=boot.events[row][i];
            if (entry[0]==0x256 || entry[0]==0x271 || entry[0]==0x2cf || entry[0]==0x27f) {
                entry[1]=(u32)back; entry[2]=0; entry[3]=0x430;
            }
        }
    pages[BOOT]=(struct z72_menu_page){boot.header,boot.callbacks};
    return pages[ROOT];
}

static struct z72_menu_page prepare_button(void)
{
    prepare_list(BUTTON,BUTTON_ID,2,2);
    return pages[BUTTON];
}

static u32 open_button(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    u32 key=z72_f2_current_button();
    if (key>=Z72_F2_BUTTONS) return 1;
    button=key;
    return z72_setup_menu_open(pages[BUTTON].header,pages[BUTTON].callbacks);
}

static u32 button_icon(u32 selected) { (void)selected;return 0xd2; }
static u32 button_name(u32 selected) { (void)selected;return first_label; }
static u32 value(void) { return 0xd7u; }
static u32 changed(void)
{
    /* The f2 button is not part of this row. */
    return (composition_options()&~(u32)(REFERENCE_BUTTON_MASK|REFERENCE_HOLD))!=REFERENCE_DEFAULT;
}

struct z72_f2_action composition_action={
    .prepare_choice=prepare_button,.open=open_button,.target=target,.save=save_target,
    .icon=button_icon,.name=button_name
};

const struct z72_feature_setup composition_menu={
    .group=Z72_PHOTO_GROUP,.label=label,.open=open,.value=value,.bind_page=bind_page,
    .help=REFERENCE_LABELS,.changed=changed
};
