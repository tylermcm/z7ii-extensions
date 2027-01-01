/* SPDX-License-Identifier: MIT */
#include "menu_font.h"
#include "menu_fallback_glyphs.h"
#include "setup_switch.h"
#include "value_images.h"
#include "xpan.h"

typedef z72_u32 u32;
enum {
    FIRST_OPTION_LABEL=1,
    CROP_LABEL=FIRST_OPTION_LABEL+Z72_VIEW_COUNT, LABEL_COUNT=CROP_LABEL+1
};
enum { FIRST_ROW=0x36b0u, CHOICE_LAYOUT=0x1187c570u };
static const unsigned char options[Z72_VIEW_COUNT]={
    Z72_VIEW_ORIGINAL,Z72_VIEW_SQUARE,Z72_VIEW_5_4,Z72_VIEW_4_3,
    Z72_VIEW_16_9,Z72_VIEW_2_1,Z72_VIEW_239_100,Z72_VIEW_XPAN
};
static struct {
    u32 header[6],title[24],rows[Z72_VIEW_COUNT][7],maps[Z72_VIEW_COUNT];
    u32 events[ROTATION_EVENTS][4],callbacks[5];
} choice;
static z72_open_setup_choice open_choice;

enum { PARENT_ID=0x36b8u, CROP_ID=0x36bcu, AREA_VALUE_SLOT=297u };
static struct setup_switch_menu parent,crop_switch;
static u32 parent_row;

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const titles[]={u"Viewfinder area",u"取景区域",u"取景區域"};
    static const unsigned short *const original[]={u"Original",u"原厂",u"原廠"};
    static const unsigned short *const names[Z72_VIEW_COUNT]={
        [Z72_VIEW_XPAN]=u"65:24 XPAN", [Z72_VIEW_SQUARE]=u"1:1", [Z72_VIEW_5_4]=u"5:4",
        [Z72_VIEW_4_3]=u"4:3", [Z72_VIEW_16_9]=u"16:9", [Z72_VIEW_2_1]=u"2:1",
        [Z72_VIEW_239_100]=u"2.39:1"
    };
    if (!offset) return titles[language];
    if (offset==CROP_LABEL) {
        static const unsigned short *const crop[]={u"Image crop",u"图片裁切",u"圖片裁切"};
        return crop[language];
    }
    const u32 area=options[offset-FIRST_OPTION_LABEL];
    return area==Z72_VIEW_ORIGINAL ? original[language] : names[area];
}

static u32 status(void) { return Z72_VALUE_NONE; }

static void refresh_parent(void)
{
    static const char *const values[Z72_VIEW_COUNT]={
        [Z72_VIEW_ORIGINAL]="3:2", [Z72_VIEW_XPAN]="65:24", [Z72_VIEW_SQUARE]="1:1",
        [Z72_VIEW_5_4]="5:4", [Z72_VIEW_4_3]="4:3", [Z72_VIEW_16_9]="16:9",
        [Z72_VIEW_2_1]="2:1", [Z72_VIEW_239_100]="2.39:1"
    };
    if (Z72_SWITCH_WORD(0xb20287b8u+12u*AREA_VALUE_SLOT)) {
        Z72_SWITCH_CALL(0x10636a07u,void,const char *,u32,u32)(values[z72_xpan_selection()],AREA_VALUE_SLOT,2);
        parent.rows[0][4]=0x1009u;
        parent.rows[0][5]=AREA_VALUE_SLOT;
    } else z72_value_image(parent.rows[0],Z72_VALUE_NONE);
    z72_value_image(parent.rows[1],z72_xpan_crop_enabled() ? Z72_VALUE_ON : Z72_VALUE_OFF);
}

static void parent_init(const u32 *page)
{
    setup_switch_page_init(page,parent.title[0],PARENT_ID+parent_row);
}

static void crop_init(const u32 *page)
{
    setup_switch_page_init(page,crop_switch.title[0],CROP_ID+!z72_xpan_crop_enabled());
}

static u32 open_area(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    parent_row=0;
    return z72_setup_menu_show_child(parent.header,choice.header,choice.callbacks);
}

static u32 open_crop(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    parent_row=1;
    return z72_setup_menu_show_child(parent.header,crop_switch.header,crop_switch.callbacks);
}

static u32 show_parent(const u32 *child)
{
    refresh_parent();
    return z72_setup_menu_show_child(child,parent.header,parent.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    const u32 header=Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    if (header==(u32)choice.header) return show_parent(choice.header);
    if (header==(u32)crop_switch.header) return show_parent(crop_switch.header);
    return 1;
}

static u32 pick_crop(u32 enabled)
{
    if (Z72_SWITCH_WORD(ROTATION_PAGE+0x28)!=(u32)crop_switch.header ||
        !z72_xpan_save_crop(enabled)) return 1;
    return show_parent(crop_switch.header);
}

static u32 crop_on(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d; return pick_crop(1); }

static u32 crop_off(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d; return pick_crop(0); }

static int back_event(u32 code)
{
    return code==0x256 || code==0x271 || code==0x2cf || code==0x27f;
}

static struct z72_menu_page prepare_parent(u32 text)
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU;
    const z72_menu_callback root_actions[]={open_area,open_crop};
    const z72_menu_callback crop_actions[]={crop_on,crop_off};
    setup_switch_prepare(&parent,PARENT_ID,root_actions,parent_init);
    setup_switch_prepare(&crop_switch,CROP_ID,crop_actions,crop_init);
    parent.header[0]=stock[0];
    parent.header[1]=stock[1];
    parent.title[0]=text;
    parent.title[1]=1;
    crop_switch.title[0]=text+CROP_LABEL;
    crop_switch.title[1]=1;
    for (u32 row=0;row<2;++row) {
        for (u32 col=0;col<7;++col) parent.rows[row][col]=Z72_SWITCH_WORD(stock[3]+4u*col);
        parent.rows[row][0]=row ? text+CROP_LABEL : text;
        parent.rows[row][1]=parent.rows[row][2]=0xffffu;
        parent.rows[row][6]=PARENT_ID+row;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *root=parent.events[row][i],*child=crop_switch.events[row][i];
            if (root[0]==0x257 || root[0]==0x25c || root[0]==0x27d || root[0]==0x252) {
                root[1]=(u32)root_actions[row]; root[2]=0; root[3]=0x430;
            } else if (back_event(root[0])) {
                root[1]=root[2]=0; root[3]=0x431;
            }
            if (child[0]==0x257 || child[0]==0x25c || child[0]==0x27d) {
                child[1]=(u32)crop_actions[row]; child[2]=0; child[3]=0x430;
            } else if (back_event(child[0])) {
                child[1]=(u32)back; child[2]=0; child[3]=0x430;
            }
        }
    }
    z72_value_image(parent.rows[0],Z72_VALUE_NONE);
    z72_value_image(parent.rows[1],Z72_VALUE_OFF);
    return (struct z72_menu_page){parent.header,parent.callbacks};
}

static void init(const u32 *page)
{
    const u32 area=z72_xpan_selection();
    u32 row=0;
    while (row+1u<Z72_VIEW_COUNT && options[row]!=area) ++row;
    setup_switch_page_init(page,choice.title[0],FIRST_ROW+row);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    parent_row=0;
    refresh_parent();
    return open_choice(parent.header,parent.callbacks);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    const u32 page=Z72_SWITCH_CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE || Z72_SWITCH_WORD(page+0x28)!=(u32)choice.header) return 1;
    const volatile unsigned short *cursor=(const volatile unsigned short *)(page+0x16);
    const u32 row=cursor[0]+cursor[1];
    if (row>=Z72_VIEW_COUNT || !z72_xpan_save(options[row])) return 1;
    return show_parent(choice.header);
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu;
    const u32 *events=(const u32 *)Z72_SWITCH_WORD(stock[4]);
    void (*copy)(void *,const void *,u32)=Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32);
    open_choice=opener;
    copy(choice.header,stock,sizeof(choice.header));
    copy(choice.title,(const void *)stock[2],sizeof(choice.title));
    copy(choice.callbacks,(const void *)0x10969c14u,sizeof(choice.callbacks));
    copy(choice.events,events,sizeof(choice.events));
    choice.title[0]=text;
    choice.title[1]=1;
    choice.header[1]=CHOICE_LAYOUT;
    choice.header[2]=(u32)choice.title;
    choice.header[3]=(u32)choice.rows;
    choice.header[4]=(u32)choice.maps;
    choice.header[5]=(Z72_VIEW_COUNT<<16)|Z72_VIEW_COUNT;
    choice.callbacks[0]=(u32)init;
    for (u32 row=0;row<Z72_VIEW_COUNT;++row) {
        u32 *item=choice.rows[row];
        copy(item,(const void *)stock[3],sizeof(choice.rows[row]));
        item[0]=text+FIRST_OPTION_LABEL+row;
        item[1]=item[2]=item[5]=0xffffu;
        item[4]=0x1000u;
        item[6]=FIRST_ROW+row;
        choice.maps[row]=(u32)choice.events;
    }
    for (u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *event=choice.events[i];
        if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d) {
            event[1]=(u32)pick;
            event[2]=0;
            event[3]=0x430;
        } else if (back_event(event[0])) {
            event[1]=(u32)back;
            event[2]=0;
            event[3]=0x430;
        } else if (event[0]==0x252 || event[0]==0x27f) {
            event[1]=event[2]=0;
            event[3]=0x430;
        }
    }
    return prepare_parent(text);
}

static const unsigned short fallback_labels[]={FIRST_OPTION_LABEL};
static const struct z72_menu_font xpan_font={
    z72_fallback_glyphs,sizeof(z72_fallback_glyphs)/sizeof(*z72_fallback_glyphs),
    fallback_labels,sizeof(fallback_labels)/sizeof(*fallback_labels)
};

const struct z72_feature_setup z72_xpan_menu={
    .group=Z72_PHOTO_GROUP,.menu_font=&xpan_font,.label_count=LABEL_COUNT,.label=label,
    .open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Choose a framing ratio for live\nview. Turn on Image crop to crop\nJPEGs and add a reversible crop\nto NEFs.",
        u"选择照片取景画幅。打开图片裁切\n后，JPEG 按所选画幅裁切，NEF\n添加可撤销的裁切信息。",
        u"選擇相片取景畫幅。啟用相片裁剪\n後，JPEG 依所選畫幅裁剪，NEF\n加入可撤銷的裁剪資訊。",
    }
};
