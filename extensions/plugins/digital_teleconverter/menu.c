/* SPDX-License-Identifier: MIT */
#include "teleconverter.h"
#include "../photo_xpan/xpan.h"
#include "display_state.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"
#include "icons.h"

typedef z72_u32 u32;
enum { TITLE, NAME_1_4, NAME_2_0, HELP, LABEL_COUNT };
enum { FIRST_ROW=0x37d0u, STOCK_OFF_LABEL=0x17au, STOCK_THREE_ROWS=0x1187c510u, STATUS_SLOT=289u };

static struct {
    u32 header[6],title[24],rows[TELE_CHOICES][7],maps[TELE_CHOICES];
    u32 events[TELE_CHOICES][ROTATION_EVENTS][4],callbacks[5];
} page;
static u32 first_label;
static z72_open_setup_choice open_page;

static int valid(u32 value) { return value<TELE_CHOICES; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("TELECONV",0x31435444u,valid);
static const u32 defaults[]={TELE_OFF};
/* Restore also runs when the slot holds the value saved before. Turning the
 * mode dial to or from U1, U2 or U3 must undo a factor chosen with a button.
 * Only a start brings that one back. */
static int restore(const u32 *words,u32 count) { (void)count; tele_apply(tele_last_restore(words[0])); return 1; }
const struct extension_settings_profile tele_profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

static u32 value(void) { return tele_choice()==TELE_OFF ? Z72_VALUE_OFF : Z72_VALUE_ON; }

/* The row keeps the kind of value it was bound with, so Off is text as well.
 * The ON and OFF pictures remain for a camera without the text slot. */
static u32 value_text(void)
{
    static const char *const texts[TELE_CHOICES]={[TELE_OFF]="OFF", [TELE_1_4]="1.4x", [TELE_2_0]="2.0x"};
    if (!Z72_SWITCH_WORD(0xb20287b8u+12u*STATUS_SLOT)) return 0;
    Z72_SWITCH_CALL(0x10636a07u,void,const char *,u32,u32)(texts[tele_choice()],STATUS_SLOT,2);
    return STATUS_SLOT;
}

static void init(const u32 *view)
{
    setup_switch_page_init(view,first_label,FIRST_ROW+tele_choice());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_page(page.header,page.callbacks);
}

static u32 save(u32 choice)
{
    /* A button may have moved the current choice away from the saved one. */
    if (!extension_settings_save(&config,choice)) return 1;
    tele_apply(choice);
    tele_last_forget();
    z72_photo_menu_refresh_status(&tele_menu);
    return 0;
}

static u32 pick_off(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return save(TELE_OFF); }
static u32 pick_1_4(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return save(TELE_1_4); }
static u32 pick_2_0(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return save(TELE_2_0); }

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu;
    const u32 *events=(const u32 *)Z72_SWITCH_WORD(stock[4]);
    static const z72_menu_callback actions[TELE_CHOICES]={pick_off,pick_1_4,pick_2_0};
    void (*copy)(void *,const void *,u32)=Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32);
    first_label=text;
    open_page=opener;
    copy(page.header,stock,sizeof(page.header));
    copy(page.title,(const void *)stock[2],sizeof(page.title));
    copy(page.callbacks,(const void *)0x10969c14u,sizeof(page.callbacks));
    page.title[0]=text;
    page.title[1]=1;
    page.header[1]=STOCK_THREE_ROWS;
    page.header[2]=(u32)page.title;
    page.header[3]=(u32)page.rows;
    page.header[4]=(u32)page.maps;
    page.header[5]=(TELE_CHOICES<<16)|TELE_CHOICES;
    page.callbacks[0]=(u32)init;
    for (u32 row=0;row<TELE_CHOICES;++row) {
        u32 *item=page.rows[row];
        copy(item,(const void *)stock[3],sizeof(page.rows[row]));
        item[0]=row==TELE_OFF ? STOCK_OFF_LABEL : text+NAME_1_4+row-TELE_1_4;
        item[1]=item[2]=0xffffu;
        item[6]=FIRST_ROW+row;
        page.maps[row]=(u32)page.events[row];
        copy(page.events[row],events,sizeof(page.events[row]));
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *event=page.events[row][i];
            if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d)
                event[1]=(u32)actions[row];
            if (event[0]==0x252 || event[0]==0x27f) {
                event[1]=event[2]=0;
                event[3]=0x430;
            }
        }
    }
    return (struct z72_menu_page){page.header,page.callbacks};
}

static const unsigned short *const titles[]={u"Digital teleconverter",u"数码增距",u"數碼增距"};

/* Help text for the ? key, with Nikon-style explicit line breaks. */
static const unsigned short *const help_text[][1]={
    {u"Crop photos to the center of the\n"
     u"frame, for the angle of view of a\n"
     u"lens about 1.4x or 2.0x longer.\n"
     u"JPEG pictures are cropped. NEF\n"
     u"(RAW) pictures keep every pixel\n"
     u"and store a crop that you can undo\n"
     u"in software such as Lightroom.\n"
     u"Choose image size Large and image\n"
     u"area FX, DX, or 16:9."},
    {u"将照片裁切到画面中央，效果相当于\n"
     u"焦距更长的镜头 (1.4x 或 2.0x)。\n"
     u"JPEG 照片会被裁切。NEF (RAW)\n"
     u"保存全部像素，并加入可在\n"
     u"Lightroom 中取消的裁切。\n"
     u"请选择图像尺寸 L，影像区域 FX、\n"
     u"DX 或 16:9。"},
    {u"將照片裁切到畫面中央，效果相當於\n"
     u"焦距更長的鏡頭 (1.4x 或 2.0x)。\n"
     u"JPEG 照片會被裁切。NEF (RAW)\n"
     u"儲存全部像素，並加入可在\n"
     u"Lightroom 中取消的裁切。\n"
     u"請選擇影像尺寸 L，影像區域 FX、\n"
     u"DX 或 16:9。"},
};

static const unsigned short *label(u32 language,u32 offset)
{
    if (offset==NAME_1_4) return u"1.4x";
    if (offset==NAME_2_0) return u"2.0x";
    return offset==HELP ? help_text[language][0] : titles[language];
}

const struct z72_feature_setup tele_menu={
    .group=Z72_PHOTO_GROUP,.label_count=LABEL_COUNT,.label=label,.help=HELP,
    .open=open,.value=value,.value_text_slot=value_text,.bind_page=bind_page,.visible=tele_supported
};

/* Three separate roles, so Fn1 and Fn2 can each switch their own factor. */
static u32 first_role,first_icon;
/* The first three follow the button roles. */
enum { MENU_1_4, MENU_2_0, MENU_CYCLE, STATUS_1_4, STATUS_2_0, VIEWFINDER_1_4, VIEWFINDER_2_0, ICON_COUNT };
/* MASK marks a grayscale picture drawn in the row's color, like Nikon's own; the status icons bring their colors. */
enum { MASK=0x100 };
static const struct z72_icon_resource pictures[ICON_COUNT]={
    [MENU_1_4]={MASK,sizeof(tele_menu_1_4),{0,0},tele_menu_1_4},
    [MENU_2_0]={MASK,sizeof(tele_menu_2_0),{0,0},tele_menu_2_0},
    [MENU_CYCLE]={MASK,sizeof(tele_menu_cycle),{0,0},tele_menu_cycle},
    [STATUS_1_4]={0,sizeof(tele_status_1_4),{0,0},tele_status_1_4},
    [STATUS_2_0]={0,sizeof(tele_status_2_0),{0,0},tele_status_2_0},
    [VIEWFINDER_1_4]={0,sizeof(tele_viewfinder_1_4),{0,0},tele_viewfinder_1_4},
    [VIEWFINDER_2_0]={0,sizeof(tele_viewfinder_2_0),{0,0},tele_viewfinder_2_0}
};
_Static_assert(MENU_1_4==(int)TELE_TOGGLE_1_4 && MENU_2_0==(int)TELE_TOGGLE_2_0 && MENU_CYCLE==(int)TELE_STEP,
               "The button pictures follow the roles");
static const unsigned short *role_name(u32 language,u32 role)
{
    static const unsigned short *const names[][TELE_ROLES]={
        {u"Teleconverter 1.4x",u"Teleconverter 2.0x",u"Teleconverter cycle"},
        {u"数码增距 1.4x",u"数码增距 2.0x",u"数码增距 切换"},
        {u"數碼增距 1.4x",u"數碼增距 2.0x",u"數碼增距 切換"}
    };
    return names[language][role];
}

#define ROLE(prefix,role) \
static u32 prefix##_target(u32 button) { return tele_button(role,button); } \
static int prefix##_save(u32 button,u32 assigned) { return tele_save_button(role,button,assigned); } \
static u32 prefix##_name(u32 assigned) { (void)assigned; return first_role+role; } \
static u32 prefix##_icon(u32 assigned) { (void)assigned; return first_icon+MENU_1_4+role; }
ROLE(low,TELE_TOGGLE_1_4)
ROLE(high,TELE_TOGGLE_2_0)
ROLE(step,TELE_STEP)
#undef ROLE

/* The crop in use, which can follow a button press by about two seconds. */
u32 tele_status_icon(u32 output)
{
    const int viewfinder=output==Z72_EVF_OUTPUT;
    switch (z72_xpan_area()) {
    case Z72_VIEW_TELE_1_4: return first_icon+(viewfinder ? VIEWFINDER_1_4 : STATUS_1_4);
    case Z72_VIEW_TELE_2_0: return first_icon+(viewfinder ? VIEWFINDER_2_0 : STATUS_2_0);
    default: return 0;
    }
}

struct z72_f2_action tele_actions[TELE_ROLES]={
    [TELE_TOGGLE_1_4]={.target=low_target,.save=low_save,.icon=low_icon,.name=low_name,.next=&tele_actions[TELE_TOGGLE_2_0]},
    [TELE_TOGGLE_2_0]={.target=high_target,.save=high_save,.icon=high_icon,.name=high_name,.next=&tele_actions[TELE_STEP]},
    [TELE_STEP]={.target=step_target,.save=step_save,.icon=step_icon,.name=step_name}
};

static void bind(u32 label_id,u32 icon_id)
{
    enum { NO_BUTTON=1u<<31 };
    first_role=label_id;
    first_icon=icon_id;
    for (u32 role=0;role<TELE_ROLES;++role) {
        tele_actions[role].title=label_id+role;
        /* Zero offers the role on every button. Older hosts cannot crop. */
        tele_actions[role].buttons=tele_supported() ? 0u : NO_BUTTON;
    }
}
const struct z72_menu_resources tele_resources={
    .labels=TELE_ROLES,.icons=ICON_COUNT,.label=role_name,.images=pictures,.bind=bind
};
