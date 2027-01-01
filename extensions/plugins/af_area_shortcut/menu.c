/* SPDX-License-Identifier: MIT */
#include "shortcut.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL Z72_SWITCH_CALL
enum { AF_MENU_CHOICE_ID=0x2f20, AF_CYCLE_ID=0x37a0, SUBJECT_CYCLE_ID=0x3820, MAX_ROWS=Z72_AF_MAX+1 };
static u32 af_choice_button,cycle_draft;
struct af_page {
    u32 header[6],title[24],rows[MAX_ROWS][7],maps[MAX_ROWS];
    u32 events[MAX_ROWS][ROTATION_EVENTS+1][4],callbacks[5];
};
static struct af_page af_choice,cycle,subject_cycle,hold_choice;
static u32 subject_choices[Z72_AF_SUBJECT_COUNT],subject_count,area_mask,subject_mask;

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const hold[]={u"Hold: AF area + AF-ON",u"按住 AF 区域 + AF-ON",u"按住 AF 區域 + AF-ON"};
    return offset==3 ? hold[language] : z72_af_cycle_label(language,offset);
}

static void bind(u32 first,u32 icon)
{
    (void)icon;
    af_cycle_action.title=first;
    af_subject_cycle_action.title=first+2;
    af_hold_action.title=first+3;
}

const struct z72_menu_resources af_shortcut_resources={.labels=4,.label=label,.bind=bind};

static void choice_init(const u32 *page,u32 target)
{
    u32 id=AF_MENU_CHOICE_ID+(target ? target-1 : 1);
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}
static void af_choice_init(const u32 *page) { choice_init(page,af_shortcut_target(af_choice_button)); }

static u32 choice_open(const struct af_page *choice)
{
    u32 button=z72_f2_current_button();
    if (button>=Z72_F2_BUTTONS) return 1;
    af_choice_button=button;
    return z72_setup_menu_open(choice->header,choice->callbacks);
}
static u32 af_menu_open(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return choice_open(&af_choice); }

static u32 choice_pick(const struct af_page *choice,const struct z72_f2_action *action,u32 a,u32 b,u32 c,u32 d)
{
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE || WORD(page+0x28)!=(u32)choice->header) return 1;
    u32 row=HALF(page+0x16)+HALF(page+0x18);
    u32 target=z72_photo_af_target(row);
    if (!target) return 1;
    return !z72_f2_assign(action,af_choice_button,target,a,b,c,d);
}
static u32 af_choice_pick(u32 a,u32 b,u32 c,u32 d) { return choice_pick(&af_choice,&af_action,a,b,c,d); }

static u32 cycle_bit(int subjects,u32 index)
{
    return subjects ? 1u<<subject_choices[index] : af_cycle_bit(z72_photo_af_target(index));
}

static u32 checkmark(u32 bit)
{
    return cycle_draft&bit ? 0xd5u : 0xd6u;
}

static void cycle_init(const u32 *page)
{
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,
            WORD((u32)page+0x28)==(u32)subject_cycle.header ? SUBJECT_CYCLE_ID : AF_CYCLE_ID);
}

static u32 open_cycle(int subjects)
{
    struct af_page *view=subjects ? &subject_cycle : &cycle;
    u32 button=z72_f2_current_button(),count=subjects ? subject_count : z72_photo_af_count();
    if (button>=Z72_F2_BUTTONS || !count) return 1;
    af_choice_button=button;
    u32 available=subjects ? subject_mask : area_mask;
    cycle_draft=(subjects ? af_subject_cycle_mask(button) : af_cycle_mask(button))&available;
    if (!cycle_draft) cycle_draft=available;
    for (u32 i=0;i<count;++i) view->rows[i+!subjects][5]=checkmark(cycle_bit(subjects,i));
    return z72_setup_menu_open(view->header,view->callbacks);
}

static u32 cycle_open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_cycle(0);
}

static u32 subject_cycle_open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_cycle(1);
}

static u32 subject_cycle_back(u32 a,u32 b,u32 c,u32 d)
{
    if (CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE ||
        WORD(ROTATION_PAGE+0x28)!=(u32)subject_cycle.header) return 1;
    return !cycle_draft || !z72_f2_assign(&af_subject_cycle_action,af_choice_button,cycle_draft,a,b,c,d);
}

static u32 cycle_pick(u32 a,u32 b,u32 c,u32 d)
{
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE) return 1;
    int subjects=WORD(page+0x28)==(u32)subject_cycle.header;
    struct af_page *view=subjects ? &subject_cycle : &cycle;
    if (WORD(page+0x28)!=(u32)view->header) return 1;
    u32 row=HALF(page+0x16)+HALF(page+0x18);
    if (!subjects && !row)
        return !cycle_draft || !z72_f2_assign(&af_cycle_action,af_choice_button,cycle_draft,a,b,c,d);
    u32 index=row-!subjects;
    if (index>=(subjects ? subject_count : z72_photo_af_count())) return 1;
    u32 bit=cycle_bit(subjects,index);
    u32 next=cycle_draft^bit;
    if (!next) return 1;
    cycle_draft=next;
    setup_set_row_status(page,&view->rows[row][5],row,checkmark(bit));
    /* A highlighted row caches its status image. Redraw it now, including
     * on the second page, as Nikon's rating checkboxes do. */
    u32 highlight=CALL(0x10634623u,u32,u32,u32,u32)(WORD(page+0x24),1,row);
    if (highlight) {
        CALL(0x1063618bu,void,u32,u32)(highlight,1);
        CALL(0x1063ba3bu,void,u32,const u32 *,u32)(page,view->rows[row],row);
    }
    CALL(0x1061db49u,void,u32)(page);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    return 0;
}

static void hold_init(const u32 *page) { choice_init(page,af_hold_target(af_choice_button)); }
static u32 hold_open(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return choice_open(&hold_choice); }
static u32 hold_pick(u32 a,u32 b,u32 c,u32 d) { return choice_pick(&hold_choice,&af_hold_action,a,b,c,d); }

static struct z72_menu_page prepare(struct af_page *view,u32 title,int multi,u32 areas,u32 pick,u32 init)
{
    int subjects=view==&subject_cycle;
    int has_done=multi && !subjects;
    const u32 *stock=(const u32 *)Z72_SETUP_MENU,*native_af=(const u32 *)0xb185600cu;
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    for (u32 i=0;i<6;++i) view->header[i]=stock[i];
    for (u32 i=0;i<24;++i) view->title[i]=WORD(WORD(0xb18545fcu+8)+i*4);
    view->title[0]=title;
    view->title[1]=1;
    view->header[2]=(u32)view->title;
    view->header[3]=(u32)view->rows;
    view->header[4]=(u32)view->maps;
    u32 count=areas+has_done;
    view->header[5]=0x80000|count;
    for (u32 row=0;row<count;++row) {
        int done=has_done && !row;
        u32 target=done ? 0 : subjects ? subject_choices[row] : z72_photo_af_target(row-has_done);
        u32 source=multi ? stock[3] : native_af[3]+z72_photo_af_source_row(row)*28;
        u32 *item=view->rows[row];
        for (u32 i=0;i<7;++i) item[i]=WORD(source+i*4);
        item[0]=done ? af_cycle_action.title+1 :
            subjects ? z72_photo_af_subject_label(target) : z72_photo_af_name(target);
        item[1]=item[2]=0xffff;
        if (multi) item[3]=0;
        item[4]=done ? 0x1000 : 0x1001;
        item[5]=done ? 0xffff : multi ? 0xd6u : z72_photo_af_icon(target);
        item[6]=subjects ? SUBJECT_CYCLE_ID+row : multi ? AF_CYCLE_ID+row : AF_MENU_CHOICE_ID+target-1;
        u32 destination=multi && !done ? 0x430 : 0x431;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=view->events[row][i];
            for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
            u32 ev=entry[0];
            if (ev==0x257 || ev==0x25c || ev==0x27d) {
                entry[1]=pick; entry[2]=0; entry[3]=destination;
            }
            if (ev==0x252 || ev==0x27f) { entry[1]=entry[2]=0; entry[3]=0x430; }
            if (subjects && (ev==0x256 || ev==0x271 || ev==0x2cf)) {
                entry[1]=(u32)subject_cycle_back; entry[2]=0; entry[3]=0x431;
            }
        }
        z72_f2_add_right(view->events[row],ROTATION_EVENTS,pick,destination);
        view->maps[row]=(u32)view->events[row];
    }
    for (u32 i=0;i<5;++i) view->callbacks[i]=WORD(0x10969c14u+i*4);
    view->callbacks[0]=init;
    return (struct z72_menu_page){view->header,view->callbacks};
}

static struct z72_menu_page af_choice_prepare(void)
{
    return prepare(&af_choice,Z72_AF_AREA_LABEL,0,z72_photo_af_count(),(u32)af_choice_pick,(u32)af_choice_init);
}
static struct z72_menu_page cycle_prepare(void)
{
    area_mask=0;
    for (u32 i=0;i<z72_photo_af_count();++i) area_mask|=cycle_bit(0,i);
    return prepare(&cycle,af_cycle_action.title,1,z72_photo_af_count(),(u32)cycle_pick,(u32)cycle_init);
}
static struct z72_menu_page subject_cycle_prepare(void)
{
    subject_count=subject_mask=0;
    for (u32 i=0;i<Z72_AF_SUBJECT_COUNT;++i) {
        u32 subject=z72_photo_af_subjects[i].subject;
        if (!subject || !z72_photo_af_subject_label(subject)) continue;
        subject_choices[subject_count++]=subject;
        subject_mask|=1u<<subject;
    }
    return prepare(&subject_cycle,af_subject_cycle_action.title,1,subject_count,(u32)cycle_pick,(u32)cycle_init);
}
/* The camera's own ten areas come first in the list. */
static struct z72_menu_page hold_prepare(void)
{
    return prepare(&hold_choice,af_hold_action.title,0,Z72_AF_NATIVE,(u32)hold_pick,(u32)hold_init);
}

/* An assignment with no registered targets must not claim the button. */
static u32 active_cycle(u32 button) { return af_cycle_mask(button)&area_mask; }
static u32 active_subject_cycle(u32 button) { return af_subject_cycle_mask(button)&subject_mask; }

static u32 cycle_icon(u32 mask) { (void)mask; return 0xd5u; }
static u32 cycle_name(u32 mask) { (void)mask; return af_cycle_action.title; }
static u32 subject_cycle_name(u32 mask) { (void)mask; return af_subject_cycle_action.title; }

struct z72_f2_action af_subject_cycle_action={
    .prepare_choice=subject_cycle_prepare,.open=subject_cycle_open,.target=active_subject_cycle,
    .save=af_subject_cycle_save,.icon=cycle_icon,.name=subject_cycle_name,.next=&af_hold_action
};

struct z72_f2_action af_cycle_action={
    .prepare_choice=cycle_prepare,.open=cycle_open,.target=active_cycle,.save=af_cycle_save,
    .icon=cycle_icon,.name=cycle_name,.next=&af_subject_cycle_action
};

/* The overview already shows the area as an icon. */
static u32 hold_name(u32 target) { (void)target; return af_hold_action.title; }
struct z72_f2_action af_hold_action={
    .prepare_choice=hold_prepare,.open=hold_open,.target=af_hold_target,.save=af_hold_save,
    .icon=z72_photo_af_icon,.name=hold_name,
    /* The AF-ON button itself has to stay AF-ON. */
    .buttons=((1u<<Z72_F2_BUTTONS)-1u)&~(1u<<2)
};

const struct z72_f2_action af_action={
    .title=Z72_AF_AREA_LABEL,.prepare_choice=af_choice_prepare,.open=af_menu_open,.target=af_shortcut_target,.save=af_shortcut_save,
    .icon=z72_photo_af_icon,.name=z72_photo_af_name,.next=&af_cycle_action
};
