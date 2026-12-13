/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "setup_switch.h"
#include "lcd_presets.h"
#include "menu_font.h"
#include "glyphs.h"
#include "menu_placement.h"
#include "menu_child.h"
#include "value_pictures.h"

typedef z72_u32 u32;
enum view { ROOT, EDITOR, INFORMATION, GRID, CHOICE };
enum label { TITLE, STANDARD, MINIMAL, COMPOSITION, EXPOSURE, PARAMETER,
             ENABLED, INFO, FRAMING, HISTOGRAM, HORIZON, HIGHLIGHTS,
             SHUTTER, APERTURE, ISO, MODE, RELEASE, FOCUS, OTHER, FOCAL,
             GRID_OFF_LABEL, FOLLOW, TWO, THIRDS, FOUR, SIX, GOLDEN, LABEL_COUNT };
enum { ROW_ID=0x36c0, GRID_VALUE_SLOT=295 };
static const unsigned char grid_styles[]={Z72_LCD_GRID_OFF,Z72_LCD_GRID_FOLLOW,Z72_LCD_GRID_TWO,
    Z72_LCD_GRID_THIRDS,Z72_LCD_GRID_FOUR,Z72_LCD_GRID_SIX,Z72_LCD_GRID_GOLDEN};
static const unsigned char counts[]={5,6,8,7};
static const unsigned short overlay_bits[]={DISP_HISTOGRAM,DISP_HORIZON,DISP_HIGHLIGHTS};

struct list {
    u32 header[6],title[32],rows[8][7],maps[8],events[8][ROTATION_EVENTS][4];
};
static struct list lists[4];
static struct setup_switch_menu choice;
static z72_open_setup_choice opener;
static u32 callbacks[5],layout[4],cursor[4],preset,first_label;
static enum view current,choice_parent;
static struct z72_menu_back_patch nested[2];
static const u32 *nested_header;
static u32 nested_back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    u32 result=z72_setup_menu_show_child(nested_header,lists[ROOT].header,callbacks);
    if (!result) nested_header=0;
    return result;
}
static u32 nested_open(const u32 *header,const u32 *cb)
{
    if (Z72_SWITCH_WORD(ROTATION_PAGE+0x28)!=(u32)lists[ROOT].header) return 1;
    for (u32 i=0;i<2;++i) if (!nested[i].header || nested[i].header==header) {
        if (!z72_menu_patch_nested_back(&nested[i],header,nested_back)) return 1;
        const unsigned short *focus=(const unsigned short *)(ROTATION_PAGE+0x16);
        cursor[ROOT]=focus[0]+focus[1];
        u32 result=z72_setup_menu_show_child(lists[ROOT].header,header,cb);
        if (!result) nested_header=header;
        return result;
    }
    return 1;
}

static u32 grid_code(void);
static u32 grid_row(void)
{
    u32 style=z72_lcd_grid_style(disp_components(preset));
    for (u32 i=0;i<sizeof(grid_styles);++i) if (grid_styles[i]==style) return i;
    return 0;
}

static u32 value(enum view view,u32 row)
{
    u32 flags=disp_settings();
    if (view==ROOT) return flags&(row==DISP_LIVE_PAGES ? DISP_INFO_PAGE : 1u<<row);
    if (view==INFORMATION) return disp_components(preset)&(1u<<row);
    return row ? disp_components(preset)&overlay_bits[row-3] : flags&(1u<<preset);
}

static u32 boolean_status(u32 enabled) { return enabled ? 0xd2u : 0xd1u; }
/* No master switch: the row opens the Display list ("--"); the code's raised
 * star shows while any Display differs from the camera's own screens. */
static u32 status(void) { return 0xd7u; }

static void refresh(void)
{
    for (u32 r=0;r<counts[ROOT];++r) lists[ROOT].rows[r][5]=boolean_status(value(ROOT,r));
    lists[EDITOR].rows[0][5]=boolean_status(value(EDITOR,0));
    lists[EDITOR].rows[1][5]=0xd7u;
    for (u32 r=3;r<=5;++r) lists[EDITOR].rows[r][5]=boolean_status(value(EDITOR,r));
    for (u32 r=0;r<counts[INFORMATION];++r)
        lists[INFORMATION].rows[r][5]=boolean_status(value(INFORMATION,r));
    /* Off is Nikon's own OFF picture; the grids use pictures composed from
     * Nikon's letters (dNN follows that custom setting), else the text slot. */
    static char follow[4]={'D','1','2',0};
    const u32 code=grid_code();
    follow[1]=(char)('0'+code/10); follow[2]=(char)('0'+code%10);
    const char *const grid_values[]={0,follow,"2x2","3x3","4x4","6x6","GOLD"};
    const unsigned char grid_pictures[]={0,code==12 ? Z72_PICTURE_D12 : code==13 ? Z72_PICTURE_D13 :
        code==14 ? Z72_PICTURE_D14 : Z72_PICTURE_COUNT,Z72_PICTURE_2X2,Z72_PICTURE_3X3,Z72_PICTURE_4X4,
        Z72_PICTURE_6X6,Z72_PICTURE_GOLD};
    u32 *grid=lists[EDITOR].rows[2],row=grid_row(),picture=row ? z72_value_picture_id(grid_pictures[row]) : 0;
    grid[4]=0x1001; grid[5]=picture ? picture : row ? 0xd7 : 0xd1;
    if (row && !picture && Z72_SWITCH_WORD(0xb20287b8u+12*GRID_VALUE_SLOT)) {
        Z72_SWITCH_CALL(0x10636a07u,void,const char *,u32,u32)(grid_values[row],GRID_VALUE_SLOT,2);
        grid[4]|=8; grid[5]=GRID_VALUE_SLOT;
    }
}

static u32 *header(enum view view) { return view==CHOICE ? choice.header : lists[view].header; }
static u32 show(enum view target)
{
    u32 *previous=header(current);
    enum view source=current;
    if (target==CHOICE) choice.title[0]=lists[choice_parent].rows[cursor[choice_parent]][0];
    else if (target!=ROOT) lists[target].title[8]=first_label+STANDARD+preset;
    refresh();
    current=target; /* The native transition can invoke init synchronously. */
    u32 result=z72_setup_menu_show_child(previous,header(target),target==CHOICE ? choice.callbacks : callbacks);
    if (result) current=source;
    return result;
}

static void list_init(const u32 *page)
{
    u32 row=current==GRID ? grid_row() : cursor[current];
    u32 id=lists[current].rows[row][6];
    if (Z72_SWITCH_CALL(0x1063bf77u,u32,void)()!=1)
        Z72_SWITCH_CALL(0x10638983u,void,const u32 *,u32)(page,id);
    Z72_SWITCH_CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void choice_init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],ROW_ID+16*CHOICE+!value(choice_parent,cursor[choice_parent]));
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return show(current==CHOICE ? choice_parent : current==EDITOR ? ROOT : EDITOR);
}

static int save_switch(int enabled)
{
    u32 row=cursor[choice_parent],bit;
    if (choice_parent==ROOT || (choice_parent==EDITOR && row==0)) {
        bit=choice_parent==EDITOR ? 1u<<preset : row==DISP_LIVE_PAGES ? DISP_INFO_PAGE : 1u<<row;
        u32 flags=disp_settings();
        return disp_save_flags(enabled ? flags|bit : flags&~bit);
    }
    bit=choice_parent==INFORMATION ? 1u<<row : overlay_bits[row-3];
    u32 layout_word=disp_components(preset);
    return disp_save_components(preset,enabled ? layout_word|bit : layout_word&~bit);
}

static u32 select_row(u32 row)
{
    if (current==CHOICE) return save_switch(row==0) ? show(choice_parent) : 1;
    cursor[current]=row;
    if (current==GRID) {
        u32 next=(disp_components(preset)&~DISP_GRID_MASK)|((u32)grid_styles[row]<<Z72_LCD_GRID_SHIFT);
        return disp_save_components(preset,next) ? show(EDITOR) : 1;
    }
    if (current==ROOT && row<DISP_LIVE_PAGES) {
        preset=row; cursor[EDITOR]=0;
        return show(EDITOR);
    }
    if (current==EDITOR) {
        if (row==1) { cursor[INFORMATION]=0; return show(INFORMATION); }
        if (row==2) return show(GRID);
    }
    choice_parent=current;
    return show(CHOICE);
}

#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) \
{ (void)a;(void)b;(void)c;(void)d;return select_row(n); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
#undef PICK
static const z72_menu_callback picks[]={pick0,pick1,pick2,pick3,pick4,pick5,pick6,pick7};

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    cursor[ROOT]=0; current=ROOT;
    refresh();
    return opener(lists[ROOT].header,callbacks);
}

static void bind_events(u32 events[ROTATION_EVENTS][4],u32 row,enum view view)
{
    for (u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *e=events[i];
        if (e[0]==0x257 || e[0]==0x25c || e[0]==0x27d || e[0]==0x252) {
            e[1]=(u32)picks[row]; e[2]=0; e[3]=0x430;
        } else if (e[0]==0x256 || e[0]==0x271 || e[0]==0x2cf || e[0]==0x27f) {
            e[1]=view==ROOT ? 0 : (u32)back; e[2]=0; e[3]=view==ROOT ? 0x431 : 0x430;
        }
    }
}

static const struct setup_switch_menu *prepare(u32 label,u32 *parent,u32 row,z72_open_setup_choice entry)
{
    (void)parent; (void)row;
    first_label=label; opener=entry;
    setup_switch_prepare(&choice,ROW_ID+16*CHOICE,picks,choice_init);
    choice.title[1]=1;
    for (u32 i=0;i<5;++i) callbacks[i]=choice.callbacks[i];
    callbacks[0]=(u32)list_init;
    const u32 *setup=(const u32 *)Z72_SETUP_MENU,*stock_layout=(const u32 *)setup[1];
    const u32 *title=(const u32 *)Z72_SWITCH_WORD(0xb18512e4u+8);
    layout[0]=7;
    for (u32 i=1;i<4;++i) layout[i]=stock_layout[i]+8;
    static const unsigned char first_row[]={STANDARD,ENABLED,SHUTTER,GRID_OFF_LABEL};
    for (enum view v=ROOT;v<CHOICE;++v) {
        struct list *list=&lists[v];
        u32 count=counts[v];
        for (u32 i=0;i<6;++i) list->header[i]=setup[i];
        if (v!=ROOT) list->header[1]=(u32)layout;
        list->header[2]=(u32)list->title; list->header[3]=(u32)list->rows; list->header[4]=(u32)list->maps;
        list->header[5]=((count>7 ? 7 : count)<<16)|count;
        for (u32 i=0;i<8;++i) {
            list->title[i]=choice.title[i];
            if (v!=ROOT) list->title[8+i]=title[8+i];
            list->title[(v==ROOT ? 8 : 16)+i]=title[24+i];
        }
        list->title[0]=label+(v==INFORMATION ? INFO : v==GRID ? FRAMING : TITLE);
        list->title[1]=1;
        if (v!=ROOT) list->title[9]=1;
        for (u32 r=0;r<count;++r) {
            u32 *item=list->rows[r];
            for (u32 i=0;i<7;++i) item[i]=((const u32 *)setup[3])[i];
            item[0]=label+first_row[v]+r;
            item[1]=item[2]=0xffff;
            item[4]=v==GRID ? 0x1000 : 0x1001;
            item[5]=0xffff; item[6]=ROW_ID+16*v+r;
            list->maps[r]=(u32)list->events[r];
            for (u32 i=0;i<ROTATION_EVENTS;++i)
                for (u32 j=0;j<4;++j) list->events[r][i][j]=choice.events[0][i][j];
            bind_events(list->events[r],r,v);
        }
    }
    const u32 extra=z72_placement_count(Z72_HOST_DISP);
    if (extra<=2) {
        for (u32 i=0;i<extra;++i) {
            struct z72_placed_row p=z72_placement_row(Z72_HOST_DISP,i);
            const struct z72_feature_setup *child=z72_feature_registry[p.feature]->setup;
            for (u32 c=0;c<7;++c) lists[ROOT].rows[p.row][c]=lists[ROOT].rows[0][c];
            lists[ROOT].rows[p.row][5]=child->value();
            lists[ROOT].rows[p.row][6]=p.id;
            for (u32 e=0;e<ROTATION_EVENTS;++e) {
                u32 *dest=lists[ROOT].events[p.row][e];
                for (u32 c=0;c<4;++c) dest[c]=choice.events[0][e][c];
                if (dest[0]==0x257 || dest[0]==0x25c || dest[0]==0x27d || dest[0]==0x252) {
                    dest[1]=(u32)child->open; dest[2]=0; dest[3]=0x430;
                }
            }
            lists[ROOT].maps[p.row]=(u32)lists[ROOT].events[p.row];
        }
        lists[ROOT].header[5]=((counts[ROOT]+extra)<<16)|(counts[ROOT]+extra);
        z72_placement_submenu(lists[ROOT].header);
        z72_placement_bind(Z72_HOST_DISP,lists[ROOT].rows,nested_open);
    }
    for (u32 r=0;r<2;++r) bind_events(choice.events[r],r,CHOICE);
    return &choice;
}

/* Framing grid display is stock d12 (shared-list row 30); a mid-group insert
 * above it renumbers it, so "Follow" names the code the list really shows. */
enum { GRID_STOCK_ROW=30 };
static u32 grid_code(void)
{
    u32 code=z72_placement_stock_code(Z72_HOST_D,GRID_STOCK_ROW);
    return code>=10 && code<=29 ? code : 12;
}

static const unsigned short *follow_label(u32 language)
{
    static unsigned short text[3][16];
    static const unsigned short *const prefix[]={u"Follow d",u"使用 D",u"使用 D"};
    unsigned short *out=text[language];
    u32 n=0;
    for (const unsigned short *c=prefix[language];*c;++c) out[n++]=*c;
    out[n++]=(unsigned short)(u'0'+grid_code()/10);
    out[n++]=(unsigned short)(u'0'+grid_code()%10);
    out[n]=0;
    return out;
}

static const unsigned short *label(u32 language,u32 offset)
{
    if (offset==FOLLOW && language<3) return follow_label(language);
    static const unsigned short *const names[][LABEL_COUNT]={
        {u"Custom photo DISP pages",u"Display 1",u"Display 2",u"Display 3",u"Display 4",u"Display 5",
         u"Page enabled",u"Shooting info",u"Framing grid",u"Histogram",u"Virtual horizon",u"Photo highlights",
         u"Shutter speed",u"Aperture",u"ISO sensitivity",u"Shooting mode",u"Release mode",u"Focus information",u"Other information",u"Focal length display",
         u"Off",u"Follow d12",u"2x2",u"3x3",u"4x4",u"6x6",u"Golden ratio"},
        {u"自定义照片 DISP 页面",u"显示 1",u"显示 2",u"显示 3",u"显示 4",u"显示 5",
         u"页面启用",u"拍摄信息",u"取景网格",u"直方图",u"水平仪",u"照片加亮",
         u"快门速度",u"光圈",u"ISO 感光度",u"拍摄模式",u"释放模式",u"对焦信息",u"其他信息",u"焦距显示",
         u"关闭",u"使用 D12",u"2x2",u"3x3",u"4x4",u"6x6",u"黄金分割"},
        {u"自訂照片 DISP 頁面",u"顯示 1",u"顯示 2",u"顯示 3",u"顯示 4",u"顯示 5",
         u"頁面啟用",u"拍攝資訊",u"取景網格",u"直方圖",u"水平儀",u"照片加亮",
         u"快門速度",u"光圈",u"ISO 感光度",u"拍攝模式",u"釋放模式",u"對焦資訊",u"其他資訊",u"焦距顯示",
         u"關閉",u"使用 D12",u"2x2",u"3x3",u"4x4",u"6x6",u"黃金分割"}
    };
    return names[language][offset];
}

static const unsigned short font_labels[]={HORIZON,GOLDEN};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,2};
const struct z72_feature_setup disp_menu={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,.open=open,.value=status,
    .prepare=prepare,.menu_font=&font,.changed=disp_customized
};
