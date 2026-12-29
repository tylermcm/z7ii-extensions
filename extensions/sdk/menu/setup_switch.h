/* SPDX-License-Identifier: MIT */
#ifndef Z72_SETUP_SWITCH_H
#define Z72_SETUP_SWITCH_H
#include "menu.h"
#define Z72_SWITCH_WORD(a) (*(volatile z72_u32 *)(a))
#define Z72_SWITCH_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    /* Kind 2 slot zero is empty on C 1.70. */
    ROTATION_PAGE_ID=0, ROTATION_PAGE_WORDS=11, ROTATION_EVENTS=16,
    ROTATION_ENABLE_ID=0x2fe0u, ROTATION_TITLE_ID=0x0a25u,
    ROTATION_TITLE_WIDGET=2
};
#define ROTATION_PAGE 0xb2bb720cu
#define SETUP_PAGE 0xb2bbc6c8u

void z72_setup_menu_publish_choice(const z72_u32 *header,const z72_u32 *callbacks);
int z72_setup_menu_can_open(void);

struct setup_switch_menu {
    z72_u32 header[6], title[24], rows[2][7], maps[2];
    z72_u32 events[2][ROTATION_EVENTS][4], callbacks[5];
};

static inline void setup_switch_page_init_text(const z72_u32 *page,z72_u32 text,z72_u32 type,z72_u32 id)
{
    z72_u32 title=Z72_SWITCH_CALL(0x10634623u,z72_u32,z72_u32,z72_u32,z72_u32)(page[9],0,ROTATION_TITLE_WIDGET);
    if (title && Z72_SWITCH_WORD(title)==ROTATION_TITLE_ID) {
        Z72_SWITCH_CALL(0x106361c9u,void,z72_u32,z72_u32,z72_u32)(title,0,0);
        Z72_SWITCH_CALL(0x106361c9u,void,z72_u32,z72_u32,z72_u32)(title,text,type);
    }
    if (Z72_SWITCH_CALL(0x1063bf77u,z72_u32,void)()!=1)
        Z72_SWITCH_CALL(0x10638983u,void,const z72_u32 *,z72_u32)(page,id);
    Z72_SWITCH_CALL(0x1063ac0du,void,const z72_u32 *,z72_u32,z72_u32)(page,id,1);
}

static inline void setup_switch_page_init(const z72_u32 *page,z72_u32 text,z72_u32 id)
{
    setup_switch_page_init_text(page,text ? text : Z72_MENU_SLOT,text ? 1 : 2,id);
}

static inline int setup_switch_slot_busy(void)
{
    volatile z72_u32 *page=(volatile z72_u32 *)ROTATION_PAGE;
    const z72_u32 *stock_header=(const z72_u32 *)0xb18545fcu;
    if (Z72_SWITCH_CALL(0x1061daafu,z72_u32,z72_u32,z72_u32)(2,ROTATION_PAGE_ID)!=(z72_u32)page ||
        Z72_SWITCH_WORD(SETUP_PAGE)!=0x01ed0002 || Z72_SWITCH_WORD(SETUP_PAGE+0x28)!=Z72_SETUP_MENU ||
        stock_header[0]!=0x9008 || stock_header[1]!=0x1187c500 ||
        stock_header[2]!=0x117ccfe8 || stock_header[3]!=0x117d4f34 ||
        stock_header[4]!=0x118111bc || stock_header[5]!=0x20002) return 1;
    for (z72_u32 i=0;i<ROTATION_PAGE_WORDS;++i)
        if (page[i]) return 1;

    const z72_u32 *maps=(const z72_u32 *)stock_header[4];
    for (z72_u32 row=0;row<2;++row) {
        const z72_u32 *events=(const z72_u32 *)maps[row];
        if (events[(ROTATION_EVENTS-1)*4]!=0x31a) return 1;
    }
    return 0;
}

static inline void setup_switch_prepare(struct setup_switch_menu *view,z72_u32 first_id,
                                        const z72_menu_callback actions[2],void (*init)(const z72_u32 *))
{
    const z72_u32 *stock_header=(const z72_u32 *)0xb18545fcu;
    const z72_u32 *stock_callbacks=(const z72_u32 *)0x10969c14u;
    /* Copy the Airplane mode layout and native navigation. All setting
     * callbacks and help links belong to this independent page. */
    const z72_u32 *stock_title=(const z72_u32 *)stock_header[2];
    const z72_u32 *stock_rows=(const z72_u32 *)stock_header[3];
    const z72_u32 *stock_maps=(const z72_u32 *)stock_header[4];
    for (z72_u32 row=0;row<2;++row) {
        const z72_u32 *events=(const z72_u32 *)stock_maps[row];
        for (z72_u32 col=0;col<7;++col) view->rows[row][col]=stock_rows[row*7+col];
        view->rows[row][1]=view->rows[row][2]=0xffff;
        view->rows[row][6]=first_id+row;
        for (z72_u32 i=0;i<ROTATION_EVENTS;++i) {
            const z72_u32 *event=events+i*4;
            z72_u32 *entry=view->events[row][i];
            for (z72_u32 col=0;col<4;++col) entry[col]=event[col];
            if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d)
                entry[1]=(z72_u32)actions[row];
            if (event[0]==0x252 || event[0]==0x27f) {
                entry[1]=entry[2]=0;
                entry[3]=0x430;
            }
        }
        view->maps[row]=(z72_u32)view->events[row];
    }
    for (z72_u32 i=0;i<24;++i) view->title[i]=stock_title[i];
    view->title[0]=0;
    view->header[0]=stock_header[0];
    view->header[1]=stock_header[1];
    view->header[2]=(z72_u32)view->title;
    view->header[3]=(z72_u32)view->rows;
    view->header[4]=(z72_u32)view->maps;
    view->header[5]=stock_header[5];
    for (z72_u32 i=1;i<5;++i) view->callbacks[i]=stock_callbacks[i];
    view->callbacks[0]=(z72_u32)init;
}

static inline void setup_switch_publish_slot(const z72_u32 *header,const z72_u32 *callbacks)
{
    volatile z72_u32 *page=(volatile z72_u32 *)ROTATION_PAGE;
    page[1]=Z72_SWITCH_WORD(SETUP_PAGE+4);
    page[4]=(z72_u32)callbacks;
    page[10]=(z72_u32)header;
    __asm__ volatile("dmb sy" ::: "memory");
    page[0]=2;
}

/* Module rows can sit in another menu or row than the caller knows. The card
 * loader shares this file for Developer mode and has no placement table. */
#ifndef Z72_CARD_LOADER
void z72_placement_status_parent(z72_u32 *cell,z72_u32 *parent,z72_u32 *row);
#endif

static inline void setup_set_row_status(z72_u32 parent,z72_u32 *cell,z72_u32 row,z72_u32 value)
{
#ifndef Z72_CARD_LOADER
    z72_placement_status_parent(cell,&parent,&row);
#endif
    *cell=value;
    z72_u32 widgets=parent ? Z72_SWITCH_WORD(parent+0x24) : 0;
    if (widgets && Z72_SWITCH_CALL(0x1063464fu,z72_u32,z72_u32,z72_u32,z72_u32)(widgets,row,0)) {
        z72_u32 status=Z72_SWITCH_CALL(0x1063466du,z72_u32,z72_u32,z72_u32,z72_u32)(widgets,row,0);
        if (status) Z72_SWITCH_CALL(0x106361cdu,void,z72_u32,z72_u32)(status,value);
    }
}

static inline void setup_switch_update_status(z72_u32 parent,z72_u32 *cell,z72_u32 row,z72_u32 enabled)
{
    setup_set_row_status(parent,cell,row,enabled ? 0xd2u : 0xd1u);
}

static inline void setup_switch_set_status(z72_u32 *cell,z72_u32 row,z72_u32 enabled)
{
    setup_switch_update_status(SETUP_PAGE,cell,row,enabled);
}

#endif
