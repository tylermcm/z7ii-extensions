/* SPDX-License-Identifier: MIT */
#include "shortcut.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL Z72_SWITCH_CALL
enum { AF_MENU_CHOICE_ID=0x2f20 };
static u32 af_choice_button;
static struct af_choice_page {
    u32 header[6],title[24],rows[Z72_AF_MAX][7],maps[Z72_AF_MAX];
    u32 events[Z72_AF_MAX][ROTATION_EVENTS+1][4],callbacks[5];
} af_choice,hold_choice;

static void choice_init(const u32 *page,u32 target)
{
    u32 id=AF_MENU_CHOICE_ID+(target ? target-1 : 1);
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}
static void af_choice_init(const u32 *page) { choice_init(page,af_shortcut_target(af_choice_button)); }
static void hold_choice_init(const u32 *page) { choice_init(page,af_hold_target(af_choice_button)); }

static u32 choice_open(const struct af_choice_page *choice)
{
    u32 button=z72_f2_current_button();
    if (button>=Z72_F2_BUTTONS) return 1;
    af_choice_button=button;
    return z72_setup_menu_open(choice->header,choice->callbacks);
}
static u32 af_menu_open(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return choice_open(&af_choice); }
static u32 hold_menu_open(u32 a,u32 b,u32 c,u32 d) { (void)a; (void)b; (void)c; (void)d; return choice_open(&hold_choice); }

static u32 choice_pick(const struct af_choice_page *choice,const struct z72_f2_action *action,u32 a,u32 b,u32 c,u32 d)
{
    u32 page=CALL(0x1063c2b3u,u32,void)();
    if (page!=ROTATION_PAGE || WORD(page+0x28)!=(u32)choice->header) return 1;
    u32 row=HALF(page+0x16)+HALF(page+0x18);
    u32 target=z72_photo_af_target(row);
    if (!target) return 1;
    return !z72_f2_assign(action,af_choice_button,target,a,b,c,d);
}
static u32 af_choice_pick(u32 a,u32 b,u32 c,u32 d) { return choice_pick(&af_choice,&af_action,a,b,c,d); }
static u32 hold_choice_pick(u32 a,u32 b,u32 c,u32 d) { return choice_pick(&hold_choice,&af_hold_action,a,b,c,d); }

static struct z72_menu_page choice_prepare(struct af_choice_page *choice,u32 count,z72_menu_callback pick,
                                           void (*init)(const u32 *))
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU,*native_af=(const u32 *)0xb185600cu;
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    for (u32 i=0;i<6;++i) choice->header[i]=stock[i];
    for (u32 i=0;i<24;++i) choice->title[i]=WORD(WORD(0xb18545fcu+8)+i*4);
    choice->title[0]=0x22a; choice->title[1]=1;
    choice->header[2]=(u32)choice->title;
    choice->header[3]=(u32)choice->rows;
    choice->header[4]=(u32)choice->maps;
    choice->header[5]=0x80000|count;
    for (u32 row=0;row<count;++row) {
        u32 target=z72_photo_af_target(row);
        u32 source=z72_photo_af_source_row(row);
        for (u32 i=0;i<7;++i) choice->rows[row][i]=WORD(native_af[3]+source*28+i*4);
        choice->rows[row][0]=z72_photo_af_name(target);
        choice->rows[row][5]=z72_photo_af_icon(target);
        choice->rows[row][1]=choice->rows[row][2]=0xffff;
        choice->rows[row][4]=0x1001;
        choice->rows[row][6]=AF_MENU_CHOICE_ID+target-1;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=choice->events[row][i];
            for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
            u32 ev=entry[0];
            if (ev==0x257 || ev==0x25c || ev==0x27d) {
                entry[1]=(u32)pick; entry[2]=0; entry[3]=0x431;
            }
            if (ev==0x252 || ev==0x27f) { entry[1]=entry[2]=0; entry[3]=0x430; }
        }
        z72_f2_add_right(choice->events[row],ROTATION_EVENTS,(u32)pick,0x431);
        choice->maps[row]=(u32)choice->events[row];
    }
    for (u32 i=0;i<5;++i) choice->callbacks[i]=WORD(0x10969c14u+i*4);
    choice->callbacks[0]=(u32)init;
    return (struct z72_menu_page){choice->header,choice->callbacks};
}
static struct z72_menu_page af_choice_prepare(void)
{
    return choice_prepare(&af_choice,z72_photo_af_count(),af_choice_pick,af_choice_init);
}
/* The camera's own ten areas come first in the list. */
static struct z72_menu_page hold_choice_prepare(void)
{
    return choice_prepare(&hold_choice,Z72_AF_NATIVE,hold_choice_pick,hold_choice_init);
}

/* The overview already shows the area as an icon. */
static u32 hold_name(u32 target) { (void)target; return af_hold_action.title; }
struct z72_f2_action af_hold_action={
    .prepare_choice=hold_choice_prepare,.open=hold_menu_open,.target=af_hold_target,.save=af_hold_save,
    .icon=z72_photo_af_icon,.name=hold_name,
    /* The AF-ON button itself has to stay AF-ON. */
    .buttons=((1u<<Z72_F2_BUTTONS)-1u)&~(1u<<2)
};
static const unsigned short *hold_label(u32 language,u32 offset)
{
    static const unsigned short *const labels[]={
        u"Hold: AF area + AF-ON",u"按住 AF 区域 + AF-ON",u"按住 AF 區域 + AF-ON"
    };
    (void)offset;
    return labels[language];
}
static void hold_bind(u32 label,u32 icon) { (void)icon; af_hold_action.title=label; }
const struct z72_menu_resources af_hold_resources={.labels=1,.label=hold_label,.bind=hold_bind};

const struct z72_f2_action af_action={
    .next=&af_hold_action,
    .title=0x22a,.prepare_choice=af_choice_prepare,.open=af_menu_open,.target=af_shortcut_target,.save=af_shortcut_save,
    .icon=z72_photo_af_icon,.name=z72_photo_af_name
};
