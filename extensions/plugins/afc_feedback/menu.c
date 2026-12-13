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
    BEEP_FOUR_ROWS=0x1187c490u, STOCK_ROWS=3, VALUE_DASHES=0xd7u,
    BEEP_ROW_ID=0x3770u, CHOICE_ROW_ID=BEEP_ROW_ID+1u
};
enum { TITLE, CHOICE, STATUS_AF_S=CHOICE+FOCUS_BEEP_COUNT, STATUS_AF_C, STATUS_ALL, LABEL_COUNT };

static struct {
    u32 rows[STOCK_ROWS+1][7],maps[STOCK_ROWS+1],events[ROTATION_EVENTS][4],callbacks[5];
} parent;
static struct {
    u32 header[6],title[24],rows[FOCUS_BEEP_COUNT][7],maps[FOCUS_BEEP_COUNT];
    u32 events[ROTATION_EVENTS+1][4],callbacks[5];
} choice;
static u32 first_label;

static void update_parent(const u32 *page)
{
    CALL(0x1070329du,void,const u32 *)(page);
    if (!page[9] || !CALL(0x1063464fu,u32,u32,u32,u32)(page[9],STOCK_ROWS,0)) return;
    u32 widget=CALL(0x1063466du,u32,u32,u32,u32)(page[9],STOCK_ROWS,0);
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

static u32 open_choice(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return z72_setup_menu_open(choice.header,choice.callbacks);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE || WORD(page+0x28)!=(u32)choice.header) return 1;
    const volatile unsigned short *cursor=(const volatile unsigned short *)(page+0x16);
    u32 row=cursor[0]+cursor[1];
    return row>=FOCUS_BEEP_COUNT || !focus_beep_save(row);
}

int focus_beep_menu_prepare(void)
{
    const u32 *header=(const u32 *)BEEP_HEADER;
    const u32 *switch_header=(const u32 *)0xb18545fcu;
    if (WORD(BEEP_PAGE)!=0x02210002u || WORD(BEEP_PAGE+0x10)!=BEEP_CALLBACKS ||
        WORD(BEEP_PAGE+0x28)!=BEEP_HEADER || header[1]!=BEEP_LAYOUT || header[3]!=BEEP_ROWS ||
        header[4]!=BEEP_MAPS || header[5]!=0x30003u || WORD(BEEP_FOUR_ROWS)!=STOCK_ROWS+1 ||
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
    u32 *row=parent.rows[STOCK_ROWS];
    copy(row,parent.rows[0],sizeof(parent.rows[0]));
    row[0]=first_label+TITLE;
    row[4]=0x1001u;
    row[5]=VALUE_DASHES;
    row[6]=BEEP_ROW_ID;
    parent.maps[STOCK_ROWS]=(u32)parent.events;
    copy(parent.events,parent_events,sizeof(parent.events));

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
        row=choice.rows[i];
        copy(row,(const void *)switch_header[3],sizeof(choice.rows[i]));
        row[0]=first_label+CHOICE+i;
        row[1]=row[2]=row[5]=0xffffu;
        row[6]=CHOICE_ROW_ID+i;
        choice.maps[i]=(u32)choice.events;
    }
    copy(choice.events,choice_events,ROTATION_EVENTS*sizeof(choice.events[0]));
    for (u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *entry=parent.events[i],*option=choice.events[i];
        switch (entry[0]) {
        case 0x257: case 0x25c: case 0x270: case 0x27d:
            entry[1]=(u32)open_choice;
            entry[3]=0x430;
            break;
        }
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
    return 1;
}

int focus_beep_menu_publish(void)
{
    if (WORD(BEEP_PAGE+0x24)) return 0;
    volatile u32 *header=(volatile u32 *)BEEP_HEADER;
    WORD(BEEP_PAGE+0x10)=(u32)parent.callbacks;
    header[1]=BEEP_FOUR_ROWS;
    header[3]=(u32)parent.rows;
    header[4]=(u32)parent.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    header[5]=((STOCK_ROWS+1)<<16)|(STOCK_ROWS+1);
    return 1;
}

static void bind(u32 text,u32 icon) { (void)icon; first_label=text; }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Focus beep",u"AF-S only",u"AF-C only",u"All",u"AF-S",u"AF-C",u"ALL"},
        {u"对焦提示音",u"仅 AF-S",u"仅 AF-C",u"全部",u"AF-S",u"AF-C",u"ALL"},
        {u"對焦提示音",u"僅 AF-S",u"僅 AF-C",u"全部",u"AF-S",u"AF-C",u"ALL"}
    };
    return labels[language][offset];
}

const struct z72_menu_resources focus_beep_resources={
    .labels=LABEL_COUNT,.label=label,.bind=bind
};
