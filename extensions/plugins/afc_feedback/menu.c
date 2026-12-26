/* SPDX-License-Identifier: MIT */
#include "feedback.h"
#include "f2_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL

enum {
    BEEP_PAGE=0xb2bbcfb8u, BEEP_HEADER=0xb1854344u, BEEP_LAYOUT=0x1187c480u,
    BEEP_ROWS=0x117d447cu, BEEP_MAPS=0x11811034u, BEEP_CALLBACKS=0x109698a4u,
    BEEP_FIVE_ROWS=0x1187c4a0u, STOCK_ROWS=3, VALUE_DASHES=0xd7u,
    FOCUS_ROW=STOCK_ROWS, ONCE_ROW, BEEP_ROW_COUNT,
    BEEP_ROW_ID=0x3770u, CHOICE_ROW_ID=BEEP_ROW_ID+1u,
    ONCE_ROW_ID=CHOICE_ROW_ID+FOCUS_BEEP_COUNT, SWITCH_ROW_ID=ONCE_ROW_ID+1u
};
enum { TITLE, CHOICE, STATUS_AF_S=CHOICE+FOCUS_BEEP_COUNT, STATUS_AF_C, STATUS_ALL, ONCE_TITLE, LABEL_COUNT };

static struct {
    u32 rows[BEEP_ROW_COUNT][7],maps[BEEP_ROW_COUNT],events[2][ROTATION_EVENTS][4],callbacks[5];
} parent;
static struct {
    u32 header[6],title[24],rows[FOCUS_BEEP_COUNT][7],maps[FOCUS_BEEP_COUNT];
    u32 events[ROTATION_EVENTS+1][4],callbacks[5];
} choice;
static struct setup_switch_menu once;
static u32 first_label;

static void update_parent(const u32 *page)
{
    CALL(0x1070329du,void,const u32 *)(page);
    setup_switch_update_status((u32)page,&parent.rows[ONCE_ROW][5],ONCE_ROW,focus_beep_once());
    if (!page[9] || !CALL(0x1063464fu,u32,u32,u32,u32)(page[9],FOCUS_ROW,0)) return;
    u32 widget=CALL(0x1063466du,u32,u32,u32,u32)(page[9],FOCUS_ROW,0);
    if (!widget) return;

    static const u32 labels[]={STATUS_AF_S,STATUS_AF_C,STATUS_ALL};
    u32 text=first_label+labels[focus_beep_mode()];
    if (WORD(widget+0xc)==1u && WORD(widget+8)==text) return;
    /* Mode 1 resolves a localized label. Measure it before painting. */
    CALL(0x106361c9u,void,u32,u32,u32)(widget,text,1);
    unsigned short extent[2]={0};
    const unsigned short *rect=(const unsigned short *)(widget+0x10);
    if (!CALL(0x1063621bu,u32,u32,unsigned short *)(widget,extent) ||
        !extent[0] || extent[0]>rect[2]-rect[0])
        CALL(0x106361c9u,void,u32,u32,u32)(widget,VALUE_DASHES,0);
}

static void init_choice(const u32 *page)
{
    u32 id=CHOICE_ROW_ID+focus_beep_mode();
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void init_once(const u32 *page)
{
    setup_switch_page_init(page,first_label+ONCE_TITLE,SWITCH_ROW_ID+!focus_beep_once());
}

static u32 open_mode(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return z72_setup_menu_open(choice.header,choice.callbacks);
}

static u32 open_once(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return z72_setup_menu_open(once.header,once.callbacks);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE) return 1;
    const volatile unsigned short *cursor=(const volatile unsigned short *)(page+0x16);
    u32 row=cursor[0]+cursor[1];
    u32 header=WORD(page+0x28);
    if (header==(u32)choice.header && row<FOCUS_BEEP_COUNT) return !focus_beep_save(row);
    if (header==(u32)once.header && row<2) return !focus_beep_save_once(row==0);
    return 1;
}

int focus_beep_menu_prepare(void)
{
    const u32 *header=(const u32 *)BEEP_HEADER;
    const u32 *switch_header=(const u32 *)0xb18545fcu;
    if (WORD(BEEP_PAGE)!=0x02210002u || WORD(BEEP_PAGE+0x10)!=BEEP_CALLBACKS ||
        WORD(BEEP_PAGE+0x28)!=BEEP_HEADER || header[1]!=BEEP_LAYOUT || header[3]!=BEEP_ROWS ||
        header[4]!=BEEP_MAPS || header[5]!=0x30003u || WORD(BEEP_FIVE_ROWS)!=BEEP_ROW_COUNT ||
        WORD(BEEP_CALLBACKS+16)!=0x1070329du || switch_header[4]!=0x118111bcu ||
        WORD(0x1187c510u)!=FOCUS_BEEP_COUNT) return 0;
    const u32 *parent_events=(const u32 *)WORD(BEEP_MAPS);
    const u32 *choice_events=(const u32 *)WORD(switch_header[4]);
    if (parent_events[(ROTATION_EVENTS-1)*4]!=0x31au ||
        choice_events[(ROTATION_EVENTS-1)*4]!=0x31au) return 0;

    void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    copy(parent.rows,(const void *)BEEP_ROWS,STOCK_ROWS*sizeof(parent.rows[0]));
    copy(parent.maps,(const void *)BEEP_MAPS,STOCK_ROWS*sizeof(parent.maps[0]));
    copy(parent.callbacks,(const void *)BEEP_CALLBACKS,sizeof(parent.callbacks));
    parent.callbacks[4]=(u32)update_parent;
    const u32 titles[]={TITLE,ONCE_TITLE},ids[]={BEEP_ROW_ID,ONCE_ROW_ID},values[]={VALUE_DASHES,0xd2u};
    const z72_menu_callback openers[]={open_mode,open_once};
    for (u32 i=0;i<2;++i) {
        u32 *row=parent.rows[STOCK_ROWS+i];
        copy(row,parent.rows[0],sizeof(parent.rows[0]));
        row[0]=first_label+titles[i];
        row[4]=0x1001u;
        row[5]=values[i];
        row[6]=ids[i];
        parent.maps[STOCK_ROWS+i]=(u32)parent.events[i];
        copy(parent.events[i],parent_events,sizeof(parent.events[i]));
        for (u32 j=0;j<ROTATION_EVENTS;++j) {
            u32 *entry=parent.events[i][j];
            switch (entry[0]) {
            case 0x257: case 0x25c: case 0x270: case 0x27d:
                entry[1]=(u32)openers[i];
                entry[3]=0x430;
                break;
            }
        }
    }

    copy(choice.header,switch_header,sizeof(choice.header));
    copy(choice.title,(const void *)switch_header[2],sizeof(choice.title));
    copy(choice.callbacks,(const void *)0x10969c14u,sizeof(choice.callbacks));
    choice.title[0]=first_label+TITLE;
    choice.title[1]=1;
    choice.header[1]=0x1187c510u;
    choice.header[2]=(u32)choice.title;
    choice.header[3]=(u32)choice.rows;
    choice.header[4]=(u32)choice.maps;
    choice.header[5]=(FOCUS_BEEP_COUNT<<16)|FOCUS_BEEP_COUNT;
    choice.callbacks[0]=(u32)init_choice;
    for (u32 i=0;i<FOCUS_BEEP_COUNT;++i) {
        u32 *row=choice.rows[i];
        copy(row,(const void *)switch_header[3],sizeof(choice.rows[i]));
        row[0]=first_label+CHOICE+i;
        row[1]=row[2]=row[5]=0xffffu;
        row[6]=CHOICE_ROW_ID+i;
        choice.maps[i]=(u32)choice.events;
    }
    copy(choice.events,choice_events,ROTATION_EVENTS*sizeof(choice.events[0]));
    for (u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *option=choice.events[i];
        switch (option[0]) {
        case 0x257: case 0x25c: case 0x27d:
            option[1]=(u32)pick;
            option[2]=0;
            option[3]=0x431;
            break;
        case 0x252: case 0x27f:
            option[1]=option[2]=0;
            option[3]=0x430;
            break;
        }
    }
    z72_f2_add_right(choice.events,ROTATION_EVENTS,(u32)pick,0x431);

    const z72_menu_callback actions[]={pick,pick};
    setup_switch_prepare(&once,SWITCH_ROW_ID,actions,init_once);
    once.title[0]=first_label+ONCE_TITLE;
    once.title[1]=1;
    return 1;
}

int focus_beep_menu_publish(void)
{
    if (WORD(BEEP_PAGE+0x24)) return 0;
    volatile u32 *header=(volatile u32 *)BEEP_HEADER;
    WORD(BEEP_PAGE+0x10)=(u32)parent.callbacks;
    header[1]=BEEP_FIVE_ROWS;
    header[3]=(u32)parent.rows;
    header[4]=(u32)parent.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    header[5]=(BEEP_ROW_COUNT<<16)|BEEP_ROW_COUNT;
    return 1;
}

static void bind(u32 text,u32 icon) { (void)icon; first_label=text; }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Focus beep",u"AF-S only",u"AF-C only",u"All",u"AF-S",u"AF-C",u"ALL",u"AF-C beep once"},
        {u"对焦提示音",u"仅 AF-S",u"仅 AF-C",u"全部",u"AF-S",u"AF-C",u"ALL",u"AF-C 仅响一次"},
        {u"對焦提示音",u"僅 AF-S",u"僅 AF-C",u"全部",u"AF-S",u"AF-C",u"ALL",u"AF-C 僅響一次"}
    };
    return labels[language][offset];
}

const struct z72_menu_resources focus_beep_resources={
    .labels=LABEL_COUNT,.label=label,.bind=bind
};
