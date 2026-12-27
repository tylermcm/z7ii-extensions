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
enum view { ROOT, EDITOR, GRID, CHOICE };
enum label { TITLE, MASTER, DISPLAY_1, DISPLAY_2, DISPLAY_3, DISPLAY_4, PARAMETER,
             ENABLED, BASIC, DETAILED, HORIZON, HISTOGRAM, FRAMING, HIGHLIGHTS, RESET,
             GRID_OFF_LABEL, FOLLOW, TWO, THIRDS, FOUR, GOLDEN, LABEL_COUNT };
enum { GRID_ROW=FRAMING-ENABLED, RESET_ROW=RESET-ENABLED, EDITOR_ROWS=RESET_ROW+1,
       NESTED_ROWS=2, LIST_ROWS=1+DISP_CHOICES+NESTED_ROWS };
enum { ROW_ID=0x36c0, GRID_VALUE_SLOT=295 };
static const unsigned char grid_styles[]={Z72_LCD_GRID_OFF,Z72_LCD_GRID_FOLLOW,Z72_LCD_GRID_TWO,
    Z72_LCD_GRID_THIRDS,Z72_LCD_GRID_FOUR,Z72_LCD_GRID_GOLDEN};
static const unsigned char counts[]={1+DISP_CHOICES,EDITOR_ROWS,sizeof(grid_styles)};
_Static_assert(EDITOR_ROWS<=LIST_ROWS && sizeof(grid_styles)<=LIST_ROWS,"list storage");
static const unsigned short editor_bits[EDITOR_ROWS]={
    [BASIC-ENABLED]=DISP_BASIC, [DETAILED-ENABLED]=DISP_DETAILED,
    [HORIZON-ENABLED]=DISP_HORIZON, [HISTOGRAM-ENABLED]=DISP_HISTOGRAM,
    [HIGHLIGHTS-ENABLED]=DISP_HIGHLIGHTS
};

struct list {
    u32 header[6],title[32],rows[LIST_ROWS][7],maps[LIST_ROWS],events[LIST_ROWS][ROTATION_EVENTS+Z72_HELP_EXTRA_EVENTS][4];
};
static struct list lists[CHOICE];
static struct setup_switch_menu choice;
static z72_open_setup_choice opener;
static u32 callbacks[5],layout[4],cursor[CHOICE],preset,first_label,nested_count;
static enum disp_target editing;
struct binding { u32 title,*status,row; };
static struct binding parents[DISP_TARGETS];
static enum view current,choice_parent;
/* Exposure graph and Focal length display follow Information display in the monitor list. */
static struct z72_menu_back_patch nested[NESTED_ROWS];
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
    for (u32 i=0;i<NESTED_ROWS;++i) if (!nested[i].header || nested[i].header==header) {
        if (!z72_menu_patch_nested_back(&nested[i],header,nested_back)) return 1;
        const unsigned short *focus=(const unsigned short *)(ROTATION_PAGE+0x16);
        cursor[ROOT]=focus[0]+focus[1];
        u32 result=z72_setup_menu_show_child(lists[ROOT].header,header,cb);
        if (!result) nested_header=header;
        return result;
    }
    return 1;
}

/* Framing grid display is stock d12 (shared-list row 30); a row added above it
 * renumbers it, so "Follow" names the code the list shows. */
enum { GRID_STOCK_ROW=30 };
static u32 grid_code(void)
{
    u32 code=z72_placement_stock_code(Z72_HOST_D,GRID_STOCK_ROW);
    return code>=10 && code<=29 ? code : 12;
}

static u32 grid_row(void)
{
    u32 style=z72_lcd_grid_style(disp_components(editing,preset));
    for (u32 i=0;i<sizeof(grid_styles);++i) if (grid_styles[i]==style) return i;
    return 0;
}

static u32 value(enum view view,u32 row)
{
    u32 flags=disp_settings(editing);
    if (view==ROOT) {
        if (row==0) return flags&DISP_MASTER;
        return flags&(row==5 ? DISP_INFO_PAGE : 1u<<(row-1));
    }
    return row ? disp_components(editing,preset)&editor_bits[row] : flags&(1u<<preset);
}

static u32 boolean_status(u32 enabled) { return enabled ? 0xd2u : 0xd1u; }
static u32 status(void) { return boolean_status(disp_settings(DISP_LCD)&DISP_MASTER); }
static u32 evf_status(void) { return boolean_status(disp_settings(DISP_EVF)&DISP_MASTER); }
static u32 monitor_changed(void) { return disp_customized(DISP_LCD); }
static u32 viewfinder_changed(void) { return disp_customized(DISP_EVF); }

static void refresh(void)
{
    for (u32 r=0;r<1+disp_choices(editing);++r) lists[ROOT].rows[r][5]=boolean_status(value(ROOT,r));
    for (u32 r=0;r<EDITOR_ROWS;++r)
        if (!r || editor_bits[r]) lists[EDITOR].rows[r][5]=boolean_status(value(EDITOR,r));
    /* Off is Nikon's own OFF picture; the grids use pictures composed from
     * Nikon's letters (dNN follows that custom setting), else the text slot. */
    static char follow[4]={'D','1','2',0};
    const u32 code=grid_code();
    follow[1]=(char)('0'+code/10); follow[2]=(char)('0'+code%10);
    const char *const grid_values[]={0,follow,"2x2","3x3","4x4","GOLD"};
    const unsigned char grid_pictures[]={0,code==12 ? Z72_PICTURE_D12 : code==13 ? Z72_PICTURE_D13 :
        code==14 ? Z72_PICTURE_D14 : Z72_PICTURE_COUNT,Z72_PICTURE_2X2,Z72_PICTURE_3X3,Z72_PICTURE_4X4,
        Z72_PICTURE_GOLD};
    u32 *grid=lists[EDITOR].rows[GRID_ROW],row=grid_row(),picture=row ? z72_value_picture_id(grid_pictures[row]) : 0;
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
    else if (target!=ROOT) lists[target].title[8]=first_label+DISPLAY_1+preset;
    refresh();
    current=target; /* The native transition can invoke init synchronously. */
    u32 result=z72_setup_menu_show_child(previous,header(target),target==CHOICE ? choice.callbacks : callbacks);
    if (result) current=source;
    return result;
}

static void list_init(const u32 *page)
{
    u32 row=current==GRID ? grid_row() : cursor[current];
    u32 id=lists[current].rows[row][6]; /* A nested row keeps its feature's ID. */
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
        bit=choice_parent==EDITOR ? 1u<<preset : row==0 ? DISP_MASTER : DISP_INFO_PAGE;
        u32 flags=disp_settings(editing);
        if (!disp_save_flags(editing,enabled ? flags|bit : flags&~bit)) return 0;
        if (bit==DISP_MASTER) setup_switch_set_status(parents[editing].status,parents[editing].row,enabled);
        return 1;
    }
    bit=editor_bits[row];
    u32 layout_word=disp_components(editing,preset);
    return disp_save_components(editing,preset,enabled ? layout_word|bit : layout_word&~bit);
}

static u32 select_row(u32 row)
{
    if (current==ROOT && row>disp_choices(editing)) return 1;
    if (current==CHOICE) return save_switch(row==0) ? show(choice_parent) : 1;
    cursor[current]=row;
    if (current==GRID) {
        u32 next=(disp_components(editing,preset)&~DISP_GRID_MASK)|((u32)grid_styles[row]<<Z72_LCD_GRID_SHIFT);
        return disp_save_components(editing,preset,next) ? show(EDITOR) : 1;
    }
    if (current==ROOT && row>=1 && row<=DISP_LIVE_PAGES) {
        preset=row-1; cursor[EDITOR]=0;
        return show(EDITOR);
    }
    if (current==EDITOR) {
        if (row==GRID_ROW) return show(GRID);
        if (row==RESET_ROW) return disp_reset_components(editing,preset) ? show(EDITOR) : 1;
    }
    choice_parent=current;
    return show(CHOICE);
}

#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) \
{ (void)a;(void)b;(void)c;(void)d;return select_row(n); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
#undef PICK
static const z72_menu_callback picks[]={pick0,pick1,pick2,pick3,pick4,pick5,pick6,pick7};

/* The two rows open one editor on the GUI task. Keep the two parent bindings
 * independent of each other and of the active live output. Only the monitor
 * list has the information display and the nested rows below it. */
static u32 open_editor(enum disp_target target)
{
    editing=target;
    u32 count=1+disp_choices(target)+(target==DISP_LCD ? nested_count : 0);
    lists[ROOT].header[5]=(count<<16)|count;
    lists[ROOT].title[0]=parents[target].title;
    lists[EDITOR].title[0]=parents[target].title;
    cursor[ROOT]=preset=0;
    current=ROOT;
    refresh();
    return opener(lists[ROOT].header,callbacks);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return open_editor(DISP_LCD);
}

static u32 open_evf(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return open_editor(DISP_EVF);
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
    parents[DISP_LCD]=(struct binding){label,parent,row};
    first_label=label;
    opener=entry;
    setup_switch_prepare(&choice,ROW_ID+16*CHOICE,picks,choice_init);
    choice.title[1]=1;
    for (u32 i=0;i<5;++i) callbacks[i]=choice.callbacks[i];
    callbacks[0]=(u32)list_init;
    const u32 *setup=(const u32 *)Z72_SETUP_MENU,*stock_layout=(const u32 *)setup[1];
    const u32 *title=(const u32 *)Z72_SWITCH_WORD(0xb18512e4u+8);
    layout[0]=7;
    for (u32 i=1;i<4;++i) layout[i]=stock_layout[i]+8;
    static const unsigned char first_row[]={MASTER,ENABLED,GRID_OFF_LABEL};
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
        list->title[0]=label+(v==GRID ? FRAMING : TITLE);
        list->title[1]=1;
        if (v!=ROOT) list->title[9]=1;
        for (u32 r=0;r<count;++r) {
            u32 *item=list->rows[r];
            for (u32 i=0;i<7;++i) item[i]=((const u32 *)setup[3])[i];
            item[0]=label+first_row[v]+r;
            item[1]=item[2]=0xffff;
            item[4]=v==GRID || (v==EDITOR && r==RESET_ROW) ? 0x1000 : 0x1001;
            item[5]=0xffff; item[6]=ROW_ID+16*v+r;
            list->maps[r]=(u32)list->events[r];
            for (u32 i=0;i<ROTATION_EVENTS;++i)
                for (u32 j=0;j<4;++j) list->events[r][i][j]=choice.events[0][i][j];
            bind_events(list->events[r],r,v);
        }
    }
    const u32 extra=z72_placement_count(Z72_HOST_DISP);
    if (extra<=NESTED_ROWS) {
        nested_count=extra;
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
        z72_placement_submenu(lists[ROOT].header);
        z72_placement_bind(Z72_HOST_DISP,lists[ROOT].rows,lists[ROOT].maps,ROTATION_EVENTS,nested_open);
    }
    for (u32 r=0;r<2;++r) bind_events(choice.events[r],r,CHOICE);
    return &choice;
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
        {u"Custom monitor shooting display",u"Custom pages",u"Display 1",u"Display 2",u"Display 3",u"Display 4",u"Information display",
         u"Page enabled",u"Basic shooting info",u"Detailed shooting info",u"Virtual horizon",
         u"Histogram",u"Framing grid",u"Photo highlights",u"Reset preset",
         u"Off",u"Follow d12",u"2x2",u"3x3",u"4x4",u"Golden ratio"},
        {u"自定义 LCD 拍摄显示",u"自定义页面",u"显示 1",u"显示 2",u"显示 3",u"显示 4",u"参数信息页",
         u"页面启用",u"基本拍摄信息",u"详细拍摄信息",u"水平仪",
         u"直方图",u"取景网格",u"照片加亮",u"恢复预设",
         u"关闭",u"使用 D12",u"2x2",u"3x3",u"4x4",u"黄金分割"},
        {u"自訂 LCD 拍攝顯示",u"自訂頁面",u"顯示 1",u"顯示 2",u"顯示 3",u"顯示 4",u"參數資訊頁",
         u"頁面啟用",u"基本拍攝資訊",u"詳細拍攝資訊",u"水平儀",
         u"直方圖",u"取景網格",u"照片加亮",u"恢復預設",
         u"關閉",u"使用 D12",u"2x2",u"3x3",u"4x4",u"黃金分割"}
    };
    return names[language][offset];
}

static const unsigned short font_labels[]={HORIZON,GOLDEN};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,2};
const struct z72_feature_setup disp_menu={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,.open=open,.value=status,
    .prepare=prepare,.menu_font=&font,.changed=monitor_changed
};

/* The preceding monitor entry prepares the common list and choice pages. */
static const struct setup_switch_menu *prepare_evf(u32 label,u32 *parent,u32 row,z72_open_setup_choice entry)
{
    (void)entry;
    parents[DISP_EVF]=(struct binding){label,parent,row};
    return &choice;
}

static const struct z72_feature_setup evf_menu={
    .group=Z72_SETUP_GROUP,
    .labels={u"Custom viewfinder shooting display",u"自定义 EVF 拍摄显示",u"自訂 EVF 拍攝顯示"},
    .open=open_evf,.value=evf_status,.prepare=prepare_evf,.changed=viewfinder_changed
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_evf={
    .setup=&evf_menu,.reset_custom=disp_reset_viewfinder
};
