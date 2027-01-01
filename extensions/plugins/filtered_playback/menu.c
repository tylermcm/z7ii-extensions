/* SPDX-License-Identifier: MIT */
#include "filter.h"
#include "playback_i.h"
#include "setup_switch.h"
#include "menu_font.h"
#include "title_glyphs.h"
#define NATIVE Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

enum { ROOT_HEADER=0xb1853984u, FILTER_CHOICE_PAGE=ROTATION_PAGE,
       CHOICE_EVENTS=16, DATE_HEADER=0xb1853fb4u,
       DATE_EVENTS=19, I_CHOICE_EVENTS=27, FILTER_ROW_ID=0x2e40u, FILTER_VALUE_ACTION=0xd7 };
enum { CONDITIONS,PROTECTION,MEDIA,RATING,DATE,DATE_EDITOR,SWITCH,FILTER_VIEW_COUNT };
enum { LABEL_CONDITIONS,LABEL_FILTER,LABEL_PROTECTION,LABEL_MEDIA,LABEL_DATE,LABEL_ANY,
       LABEL_ALL,LABEL_PROTECTED,LABEL_UNPROTECTED,LABEL_PHOTOS,LABEL_UNRATED,LABEL_ON,LABEL_OFF,LABEL_COUNT };
static void copy_bytes(void *to,const void *from,z72_u32 bytes)
{
    NATIVE(0x10360facu,void,void *,const void *,z72_u32)(to,from,bytes);
}

struct filter_page {
    z72_u32 header[6],title[24],rows[7][7],maps[7],events[7][CHOICE_EVENTS][4];
};
static struct filter_page pages[FILTER_VIEW_COUNT];
#define PAGE(view) pages[view]
static struct {
    z72_u32 layout[4],callbacks[2][5],date_widgets[15][8],date_events[DATE_EVENTS][4];
    z72_u32 i_headers[FILTER_VIEW_COUNT][6],i_titles[FILTER_VIEW_COUNT][5][8];
    z72_u32 i_choice_maps[FILTER_VIEW_COUNT][7],i_choice_events[FILTER_VIEW_COUNT][7][I_CHOICE_EVENTS][4];
} filter_menu;
static z72_open_setup_choice open_setup;
static z72_u32 first_label;
static z72_u32 view=CONDITIONS,focus,opened_from_i,refresh_i;
enum { FROM_MENU, FROM_I, FROM_EMPTY };
static struct playback_date {
    unsigned short year;
    unsigned char month,day;
} draft_date;
static z72_u32 date_field;
static void date_page_init(const z72_u32 *page);

static z72_u32 choice_address(void)
{
    return opened_from_i ? z72_playback_i_choice_address() : FILTER_CHOICE_PAGE;
}

static z72_u32 *view_header(z72_u32 page_view)
{
    return opened_from_i ? filter_menu.i_headers[page_view] : PAGE(page_view).header;
}

static int save_settings(z72_u32 next)
{
    z72_u32 previous=filter_value();
    if (!filter_save(next)) return 0;
    if (previous!=next && opened_from_i==FROM_I && ((previous|next)&Z72_FILTER_ENABLED)) refresh_i=1;
    return 1;
}

static void begin_date(void)
{
    z72_u32 packed=filter_value()>>Z72_DATE_SHIFT;
    if (packed) {
        draft_date.year=1980+(packed>>9);
        draft_date.month=(packed>>5)&15;
        draft_date.day=packed&31;
    } else {
        z72_u32 clock[2]={0};
        union { struct playback_date date; z72_u32 buffer[4]; } local={0};
        NATIVE(0x106fce95u,void,z72_u32 *,z72_u32)(clock,1);
        NATIVE(0x1063c9d7u,void,const z72_u32 *,void *)(clock,&local);
        draft_date=local.date;
    }
    /* The original date widget encodes the year as two digits after "20". */
    if (draft_date.year<2000 || draft_date.year>2099 || draft_date.month<1 ||
        draft_date.month>12 || draft_date.day<1 ||
        draft_date.day>dcim_days_in_month(draft_date.year,draft_date.month))
        draft_date=(struct playback_date){2000,1,1};
    date_field=0;
}

static void redraw_page(const z72_u32 *page)
{
    NATIVE(0x1061db49u,void,const z72_u32 *)(page);
    NATIVE(0x10635a8bu,void,z72_u32,z72_u32,z72_u32)(0x106355a1u,3,7);
}

static void rating_markers(const z72_u32 *page,z72_u32 selected)
{
    struct filter_page *rating=&PAGE(RATING);
    for (z72_u32 row=0;row<COUNT(rating->rows);++row) {
        z72_u32 value=(selected&(1u<<row)) ? 0xd5u : 0xd6u;
        rating->rows[row][5]=value;
        z72_u32 widget=NATIVE(0x1063466du,z72_u32,z72_u32,z72_u32,z72_u32)(page[9],row,0);
        if (widget) {
            NATIVE(0x106361cdu,void,z72_u32,z72_u32)(widget,value);
            z72_u32 highlight=NATIVE(0x10634623u,z72_u32,z72_u32,z72_u32,z72_u32)(page[9],1,row);
            NATIVE(0x1063618bu,void,z72_u32,z72_u32)(highlight,1);
            NATIVE(0x1063ba3bu,void,const z72_u32 *,const z72_u32 *,z72_u32)(page,rating->rows[row],row);
        }
    }
}

static void set_markers(const z72_u32 *page,z72_u32 selected)
{
    const struct filter_page *current=&PAGE(view);
    z72_u32 rows=current->header[5]&0xffff;
    for (z72_u32 row=0;row<rows;++row)
        NATIVE(0x1063ac0du,void,const z72_u32 *,z72_u32,z72_u32)(
            page,current->rows[row][6],(selected>>row)&1);
}

static void page_init(const z72_u32 *page)
{
    z72_u32 config=filter_value(),row=focus,selected=0;
    switch (view) {
    case SWITCH: row=(config&Z72_FILTER_ENABLED) ? 0 : 1; selected=1u<<row; break;
    case PROTECTION: row=(config>>Z72_PROTECTION_SHIFT)&3; selected=1u<<row; break;
    case MEDIA: row=(config>>Z72_MEDIA_SHIFT)&3; selected=1u<<row; break;
    case RATING:
        selected=(config>>Z72_RATING_SHIFT)&RATING_ALL;
        if (!selected) selected=1;
        break;
    case DATE: row=(config>>Z72_DATE_SHIFT)!=0; selected=1u<<row; break;
    case DATE_EDITOR: date_page_init(page); return;
    }
    if (NATIVE(0x1063bf77u,z72_u32,void)()!=1)
        NATIVE(0x10638983u,void,const z72_u32 *,z72_u32)(page,PAGE(view).rows[row][6]);
    if (view==RATING) rating_markers(page,selected);
    else if (selected) set_markers(page,selected);
}

static z72_u32 change_page(z72_u32 next,z72_u32 row,int entry)
{
    z72_u32 old_view=view,old_focus=focus;
    const z72_u32 *previous=view_header(view);
    view=next;
    focus=row;
    struct z72_menu_page page={view_header(next),filter_menu.callbacks[!!opened_from_i]};
    z72_u32 result;
    if (opened_from_i) result=z72_playback_i_open(page);
    else if (entry) result=open_setup(page.header,page.callbacks);
    else result=z72_setup_menu_show_child(previous,page.header,page.callbacks);
    if (result) { view=old_view; focus=old_focus; }
    return result;
}

static z72_u32 show_page(z72_u32 next,z72_u32 row) { return change_page(next,row,0); }

static z72_u32 open_conditions(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    opened_from_i=z72_playback_i_active() ? FROM_I : FROM_MENU;
    if (!opened_from_i && WORD(FILTER_CHOICE_PAGE+0x24)) return 1;
    return change_page(CONDITIONS,0,1);
}

static z72_u32 open_switch(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    /* The ordinary empty-playback page can open the switch directly so a
     * filter with no matches can always be turned off. Its native entry
     * callback already counts the catalogue afresh when Back restores it. */
    opened_from_i=z72_playback_i_active() ? FROM_I : FROM_EMPTY;
    if (opened_from_i==FROM_EMPTY && !(filter_value()&Z72_FILTER_ENABLED)) return 0;
    return show_page(SWITCH,0);
}

static z72_u32 back_to_conditions(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (view==DATE_EDITOR) return show_page(DATE,0);
    return show_page(CONDITIONS,view-PROTECTION);
}

static z72_u32 pick(z72_u32 row)
{
    z72_u32 config=filter_value();
    switch (view) {
    case CONDITIONS: return show_page(PROTECTION+row,0);
    case SWITCH:
        return save_settings((config&~Z72_FILTER_ENABLED)|(row==0)) ? 0u : 1u;
    case PROTECTION:
        if (!save_settings((config&~(3u<<Z72_PROTECTION_SHIFT))|(row<<Z72_PROTECTION_SHIFT))) return 1;
        return show_page(CONDITIONS,0);
    case MEDIA:
        if (!save_settings((config&~(3u<<Z72_MEDIA_SHIFT))|(row<<Z72_MEDIA_SHIFT))) return 1;
        return show_page(CONDITIONS,1);
    case RATING: {
        z72_u32 mask=(config>>Z72_RATING_SHIFT)&RATING_ALL;
        mask=row ? mask^(1u<<row) : 0;
        if (!save_settings((config&~(RATING_ALL<<Z72_RATING_SHIFT))|(mask<<Z72_RATING_SHIFT))) return 1;
        const z72_u32 *page=(const z72_u32 *)choice_address();
        rating_markers(page,mask ? mask : 1);
        redraw_page(page);
        break;
    }
    case DATE:
        if (row) { begin_date(); return show_page(DATE_EDITOR,0); }
        if (!save_settings(config&((1u<<Z72_DATE_SHIFT)-1))) return 1;
        return show_page(CONDITIONS,3);
    }
    return 0;
}

#include "date_editor.h"

#define PICK(n) static z72_u32 pick##n(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d) \
    { (void)a; (void)b; (void)c; (void)d; return pick(n); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6)
#undef PICK

static z72_u32 is_select(z72_u32 event)
{
    return event==0x257 || event==0x25c || event==0x27d;
}

static void back_from_i_choice(void)
{
    if (view==CONDITIONS || view==SWITCH)
        z72_playback_i_back(opened_from_i==FROM_EMPTY);
    else
        back_to_conditions(0,0,0,0);
}

static void switch_on(void) { if (!pick(0)) back_from_i_choice(); }
static void switch_off(void) { if (!pick(1)) back_from_i_choice(); }

static void prepare_i_choices(z72_u32 page_view,z72_u32 count,z72_u32 title,const z72_u32 *actions)
{
    z72_u32 *header=filter_menu.i_headers[page_view];
    copy_bytes(header,PAGE(page_view).header,sizeof(PAGE(page_view).header));
    header[0]=0x8808u;
    header[1]=count==7 ? 0x1187cb00u :
        count==4 ? 0x1187cad0u : count==3 ? 0x1187cac0u : 0x1187cab0u;
    header[2]=(z72_u32)filter_menu.i_titles[page_view];
    header[4]=(z72_u32)filter_menu.i_choice_maps[page_view];
    z72_u32 (*widgets)[8]=filter_menu.i_titles[page_view];
    copy_bytes(widgets,(const void *)0x118940b0u,sizeof(filter_menu.i_titles[0]));
    copy_bytes(widgets[3],(const void *)0x117cd008u,32);
    z72_u32 rect=WORD(header[1]+4);
    z72_u32 first=WORD(rect)>>16,last=WORD(rect+(count-1)*8+4)>>16;
    widgets[0][4]=((first-44)<<16)|0x4e;
    widgets[0][5]=((last+12)<<16)|0x280;
    widgets[1][4]=((first-46)<<16)|0x4c;
    widgets[1][5]=((last+14)<<16)|0x282;
    widgets[2][0]=title;
    widgets[2][4]=((first-40)<<16)|0x60;
    widgets[2][5]=((first-2)<<16)|0x270;
    for (z72_u32 row=0;row<count;++row) {
        z72_u32 (*map)[4]=filter_menu.i_choice_events[page_view][row];
        filter_menu.i_choice_maps[page_view][row]=(z72_u32)map;
        copy_bytes(map,(const void *)0x1189fce4u,26*16);
        copy_bytes(map[26],map[25],16);
        map[25][0]=0x27f;
        for (z72_u32 i=0;i<I_CHOICE_EVENTS;++i) {
            z72_u32 *event=map[i];
            if (event[1]==0x10723aebu) event[1]=(z72_u32)z72_playback_i_close;
            if (is_select(event[0]) || event[0]==0x270) {
                event[1]=actions[row]; event[2]=0; event[3]=0x4a;
                if (page_view==SWITCH) event[1]=row ? (z72_u32)switch_off : (z72_u32)switch_on;
            } else if (event[0]==0x256 || event[0]==0x271 || event[0]==0x252 || event[0]==0x27f) {
                event[1]=(z72_u32)back_from_i_choice; event[2]=0; event[3]=0x4a;
            }
        }
    }
}

static void prepare_pages(void)
{
    const struct {
        z72_u32 title,count,layout,labels[7];
    } spec[]={
        {first_label+LABEL_CONDITIONS,4,0,{first_label+LABEL_PROTECTION,first_label+LABEL_MEDIA,0x49b,first_label+LABEL_DATE}},
        {first_label+LABEL_PROTECTION,3,0x1187c510,{first_label+LABEL_ANY,first_label+LABEL_PROTECTED,first_label+LABEL_UNPROTECTED}},
        {first_label+LABEL_MEDIA,3,0x1187c510,{first_label+LABEL_ALL,first_label+LABEL_PHOTOS,0x366}},
        {0x49b,7,0x1187c560,{first_label+LABEL_ANY,first_label+LABEL_UNRATED,0x14f,0x14e,0x14d,0x14c,0x14b}},
        {first_label+LABEL_DATE,2,0x1187c500,{first_label+LABEL_ANY,0x159}},
        {0,0,0,{0}}, /* The date editor owns a native widget layout. */
        {first_label+LABEL_FILTER,2,0x1187c500,{first_label+LABEL_ON,first_label+LABEL_OFF}},
    };
    const z72_u32 *choice=(const z72_u32 *)0xb18545fcu;
    const z72_u32 actions[]={(z72_u32)pick0,(z72_u32)pick1,(z72_u32)pick2,
        (z72_u32)pick3,(z72_u32)pick4,(z72_u32)pick5,(z72_u32)pick6};
    copy_bytes(filter_menu.layout,(const void *)WORD(ROOT_HEADER+4),sizeof(filter_menu.layout));
    filter_menu.layout[0]=4;
    for (z72_u32 index=0;index<COUNT(spec);++index) {
        const z72_u32 this_view=index,count=spec[index].count;
        struct filter_page *page=&pages[index];
        if (this_view==DATE_EDITOR) {
            prepare_date_page();
            continue;
        }
        copy_bytes(page->header,choice,sizeof(page->header));
        copy_bytes(page->title,(const void *)choice[2],sizeof(page->title));
        page->title[0]=spec[index].title; page->title[1]=1;
        if (this_view==CONDITIONS || this_view==RATING) page->header[0]=WORD(ROOT_HEADER);
        page->header[1]=spec[index].layout ? spec[index].layout : (z72_u32)filter_menu.layout;
        page->header[2]=(z72_u32)page->title;
        page->header[3]=(z72_u32)page->rows;
        page->header[4]=(z72_u32)page->maps;
        page->header[5]=(count<<16)|count;
        for (z72_u32 row=0;row<count;++row) {
            z72_u32 *item=page->rows[row];
            item[0]=spec[index].labels[row];
            item[1]=item[2]=0xffffu;
            item[4]=this_view==CONDITIONS ? 0x1001u : 0x1000u;
            item[5]=this_view==CONDITIONS ? FILTER_VALUE_ACTION : 0xffffu;
            if (this_view==RATING) {
                item[3]=4; item[4]=5; item[5]=row ? 0xd6 : 0xd5;
            }
            item[6]=FILTER_ROW_ID+index*8+row;
            page->maps[row]=(z72_u32)page->events[row];
            copy_bytes(page->events[row],(const void *)0x117ef0a8u,sizeof(page->events[row]));
            for (z72_u32 i=0;i<CHOICE_EVENTS;++i) {
                z72_u32 *event=page->events[row][i];
                if (is_select(event[0])) {
                    event[1]=actions[row]; event[2]=0;
                    event[3]=this_view==SWITCH ? 0x431 : 0x430;
                }
                if (this_view!=CONDITIONS && this_view!=SWITCH &&
                    (event[0]==0x256 || event[0]==0x271 || event[0]==0x2cf || event[0]==0x27f)) {
                    event[1]=(z72_u32)back_to_conditions; event[2]=0; event[3]=0x430;
                }
            }
        }
        prepare_i_choices(this_view,count,spec[index].title,actions);
    }
}


static const unsigned short *label(z72_u32 language,z72_u32 offset)
{
    static const unsigned short *const names[][LABEL_COUNT]={
        {u"Filtered playback criteria",u"Filtered playback",u"Protection status",u"Image type",u"Shooting date",
         u"Any",u"All",u"Protected only",u"Unprotected only",u"Photos only",u"Unrated",u"On",u"Off"},
        {u"筛选的播放条件",u"筛选的播放",u"保护状态",u"影像类型",u"拍摄日期",u"不限",u"全部",
         u"仅已保护",u"仅未保护",u"仅照片",u"无评级",u"开启",u"关闭"},
        {u"篩選的播放條件",u"篩選的播放",u"保護狀態",u"影像類型",u"拍攝日期",u"不限",u"全部",
         u"僅已保護",u"僅未保護",u"僅相片",u"無評分",u"開啟",u"關閉"}
    };
    return names[language][offset];
}

int filter_menu_ready(void)
{
    return WORD(DATE_HEADER)==0x2000u && WORD(DATE_HEADER+8)==0x117c4768u &&
        WORD(DATE_HEADER+16)==0x11810e9cu && WORD(0x1189fce4u+25*16)==0x31au &&
        WORD(0x117ef0a8u+(CHOICE_EVENTS-1)*16)==0x31au;
}

static z72_u32 enabled_status(void) { return (filter_value()&Z72_FILTER_ENABLED) ? 0xd2u : 0xd1u; }
static struct z72_playback_i_row i_rows[2];
static struct z72_menu_page bind_page(z72_u32 text,z72_open_setup_choice opener)
{
    first_label=text;
    open_setup=opener;
    prepare_pages();
    copy_bytes(filter_menu.callbacks[0],(const void *)0x10969c14u,sizeof(filter_menu.callbacks[0]));
    filter_menu.callbacks[0][0]=(z72_u32)page_init;
    filter_menu.callbacks[1][0]=(z72_u32)page_init;
    filter_menu.callbacks[1][1]=0x10703273u;
    filter_menu.callbacks[1][2]=0x1074fb7du;
    filter_menu.callbacks[1][3]=0x10703275u;
    i_rows[0]=(struct z72_playback_i_row){text+LABEL_FILTER,FILTER_ROW_ID-2,open_switch,enabled_status};
    i_rows[1]=(struct z72_playback_i_row){text+LABEL_CONDITIONS,FILTER_ROW_ID-3,open_conditions,0};
    return (struct z72_menu_page){PAGE(CONDITIONS).header,filter_menu.callbacks[0]};
}

static struct z72_menu_page first_i_page(void)
{
    return (struct z72_menu_page){filter_menu.i_headers[CONDITIONS],filter_menu.callbacks[1]};
}

static int take_refresh(void)
{
    int changed=refresh_i;
    refresh_i=0;
    return changed;
}

static z72_u32 value(void) { return FILTER_VALUE_ACTION; }

static const unsigned short title_labels[]={LABEL_CONDITIONS,LABEL_FILTER};
static const struct z72_menu_font title_font={filter_glyphs,COUNT(filter_glyphs),title_labels,COUNT(title_labels)};
const struct z72_feature_setup filter_setup={
    .group=Z72_PLAYBACK_TOP_GROUP,.label_count=LABEL_COUNT,.label=label,.menu_font=&title_font,
    .value=value,.open=open_conditions,.bind_page=bind_page,
    .help_text={
        u"Choose which photos to show by\nprotection, file type, rating, or\ndate. Enable Filtered playback in\nthe playback i menu.",
        u"设置保护状态、文件类型、评级\n或拍摄日期。在回放 i 菜单开启\n筛选的播放。",
        u"設定保護狀態、檔案類型、評分\n或拍攝日期。在重播 i 選單啟用\n篩選重播。",
    }
};
const struct z72_playback_i_menu filter_i_menu={i_rows,COUNT(i_rows),first_i_page,open_switch,take_refresh};
