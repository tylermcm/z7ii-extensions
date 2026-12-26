/* SPDX-License-Identifier: MIT */
#include "native.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
enum { OPTION_ROWS=7, OPTION_ID=0x3640, HEADING=0xff };

/* C 1.70 Fn1 confirmation values in native row order, plus Fn2 power zoom -. */
static const unsigned char roles[Z72_F2_STOCK_ROWS]={
    HEADING,9,8,7,6,5,4,3,0x0a,1,0x0d,0x0e,0x0f,0x10,0x0b,Z72_FN_SYNC,0x0c,
    0x52,0x53,0x4d,0x4c,0x4e,0x11,Z72_FN_ZOOM,Z72_FN_MY_MENU,Z72_FN_MY_MENU_TOP,
    Z72_FN_PLAYBACK,Z72_FN_PROTECT,
    HEADING,0x1c,0x28,0x22,0x27,0x1f,0x23,0x1b,0x29,0x24,0x25,0x26,0x20,
    0x1d,0x1a,Z72_FN_RATING,0x1e,0
};
static const unsigned char option_counts[]={3,3,7};
static const unsigned char option_arguments[][OPTION_ROWS]={
    {0,1,2},{0,1,2},{6,5,4,3,2,1,0}
};
static const u32 option_headers[]={0xb1850b7cu,0xb1850b94u,0xb1850bacu};
static u32 assignments,nav_assignments[Z72_F2_NAV_BUTTONS],button,option_group,option_role;

struct fn_menu_header {
    u32 header[6],title[24],callbacks[5];
};
static struct fn_menu_header option_page;
static u32 option_rows[OPTION_ROWS][7],option_maps[OPTION_ROWS],option_events[OPTION_ROWS][ROTATION_EVENTS+1][4];

static u32 option_kind(u32 role)
{
    if (role==Z72_FN_SYNC) return 0;
    if (role==Z72_FN_ZOOM) return 1;
    if (role==Z72_FN_RATING) return 2;
    return 3;
}

static u32 role_row(u32 role)
{
    for (u32 i=0;i<Z72_F2_STOCK_ROWS;++i) if (roles[i]==role) return i;
    return Z72_F2_STOCK_ROWS;
}

static u32 assignment_index(u32 value)
{
    return role_row((value&Z72_FN_ROLE_MASK)-1);
}

static const u32 *stock_row(u32 row)
{
    u32 header=row==18 ? 0xb1850bc4u : 0xb1850b64u;
    u32 index=row==18 ? 17 : row-(row>18);
    return (const u32 *)WORD(header+12)+7*index;
}

static int valid_value(u32 value)
{
    if (!value) return 1;
    u32 role=(value&Z72_FN_ROLE_MASK)-1,aux=value>>Z72_FN_ARGUMENT_SHIFT;
    u32 kind=option_kind(role);
    return role_row(role)!=Z72_F2_STOCK_ROWS && aux<(kind<3 ? option_counts[kind] : 1u);
}

static int valid(u32 word)
{
    if (word>>(Z72_FN_FIELD_BITS*Z72_F2_LEGACY_EXTRA_BUTTONS)) return 0;
    for (u32 i=0;i<Z72_F2_LEGACY_EXTRA_BUTTONS;++i) {
        u32 value=(word>>(Z72_FN_FIELD_BITS*i))&((1u<<Z72_FN_FIELD_BITS)-1);
        if (!valid_value(value)) return 0;
    }
    return 1;
}

static int valid_nav(const u32 *values,u32 count)
{
    if (count!=Z72_F2_NAV_BUTTONS) return 0;
    for (u32 i=0;i<count;++i)
        if (!valid_value(values[i]) || z72_fn_image_role((values[i]&Z72_FN_ROLE_MASK)-1)) return 0;
    return 1;
}

static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("FNKEYS",0x314e464bu,valid);
static struct extension_settings_file nav_settings=Z72_EXTENSION_SETTINGS("NAVKEYS",0x3156414eu,0);

void z72_fn_load(void)
{
    int value=extension_settings_select(&settings);
    __atomic_store_n(&assignments,value<0 ? 0 : (u32)value,__ATOMIC_RELEASE);
    u32 nav[Z72_F2_NAV_BUTTONS]={0};
    extension_settings_load_record(&nav_settings,nav,Z72_F2_NAV_BUTTONS,valid_nav);
    for (u32 i=0;i<Z72_F2_NAV_BUTTONS;++i)
        __atomic_store_n(&nav_assignments[i],nav[i],__ATOMIC_RELEASE);
}

static u32 target(u32 key)
{
    if (key<Z72_F2_NATIVE_BUTTONS || key>=Z72_F2_BUTTONS) return 0;
    if (key>=Z72_F2_UP_BUTTON)
        return __atomic_load_n(&nav_assignments[key-Z72_F2_UP_BUTTON],__ATOMIC_ACQUIRE);
    u32 shift=Z72_FN_FIELD_BITS*(key-Z72_F2_NATIVE_BUTTONS);
    return (__atomic_load_n(&assignments,__ATOMIC_ACQUIRE)>>shift)&((1u<<Z72_FN_FIELD_BITS)-1);
}

static int save(u32 key,u32 value)
{
    if (key<Z72_F2_NATIVE_BUTTONS || key>=Z72_F2_BUTTONS) return 0;
    if (key>=Z72_F2_UP_BUTTON) {
        u32 index=key-Z72_F2_UP_BUTTON,nav[Z72_F2_NAV_BUTTONS];
        for (u32 i=0;i<Z72_F2_NAV_BUTTONS;++i)
            nav[i]=__atomic_load_n(&nav_assignments[i],__ATOMIC_ACQUIRE);
        if (nav[index]==value) return 1;
        nav[index]=value;
        if (!extension_settings_save_record(&nav_settings,nav,Z72_F2_NAV_BUTTONS,valid_nav)) return 0;
        __atomic_store_n(&nav_assignments[index],value,__ATOMIC_RELEASE);
        return 1;
    }
    u32 shift=Z72_FN_FIELD_BITS*(key-Z72_F2_NATIVE_BUTTONS);
    u32 old=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    u32 next=(old&~(((1u<<Z72_FN_FIELD_BITS)-1)<<shift))|(value<<shift);
    if (old==next) return 1;
    if (!extension_settings_save(&settings,next)) return 0;
    __atomic_store_n(&assignments,next,__ATOMIC_RELEASE);
    return 1;
}

static u32 icon(u32 value)
{
    u32 row=assignment_index(value);
    return row<Z72_F2_STOCK_ROWS ? stock_row(row)[5] : 0xd7u;
}

static u32 name(u32 value)
{
    u32 row=assignment_index(value);
    return row<Z72_F2_STOCK_ROWS ? stock_row(row)[0] : 0;
}

static void option_focus(const u32 *page)
{
    u32 selected=target(button),aux=selected>>Z72_FN_ARGUMENT_SHIFT;
    u32 row=option_role==Z72_FN_ZOOM ? 1 : 0;
    if ((selected&Z72_FN_ROLE_MASK)==option_role+1)
        for (u32 i=0;i<option_counts[option_group];++i)
            if (option_arguments[option_group][i]==aux) row=i;
    setup_switch_page_init(page,option_page.title[0],OPTION_ID+row);
}

static u32 option_pick(u32 a,u32 b,u32 c,u32 d)
{
    if (CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE ||
        WORD(ROTATION_PAGE+0x28)!=(u32)option_page.header) return 1;
    u32 row=HALF(ROTATION_PAGE+0x16)+HALF(ROTATION_PAGE+0x18);
    if (row>=option_counts[option_group]) return 1;
    u32 value=(option_role+1)|(option_arguments[option_group][row]<<Z72_FN_ARGUMENT_SHIFT);
    if (!z72_f2_assign(&z72_fn_action,button,value,a,b,c,d)) return 1;
    z72_f2_stock_option_done(button);
    return 0;
}

static u32 open_options(u32 key,u32 value)
{
    u32 role=value-1,group=option_kind(role);
    button=key;
    option_role=role;
    option_group=group;
    option_page.title[0]=name(value);
    option_page.header[5]=0x80000u|option_counts[group];
    const u32 *rows=(const u32 *)WORD(option_headers[group]+12);
    for (u32 i=0;i<option_counts[group];++i) {
        for (u32 j=0;j<7;++j) option_rows[i][j]=rows[7*i+j];
        option_rows[i][6]=OPTION_ID+i;
    }
    return z72_setup_menu_open(option_page.header,option_page.callbacks);
}

static struct z72_f2_stock_choice stock_choice(u32 key,u32 row)
{
    u32 role=roles[row];
    if (key>=Z72_F2_UP_BUTTON && z72_fn_image_role(role)) return (struct z72_f2_stock_choice){0};
    return (struct z72_f2_stock_choice){
        .row=stock_row(row),.value=role==HEADING ? 0 : role+1,
        .open=option_kind(role)<3 ? open_options : 0
    };
}

static struct z72_menu_page prepare(void)
{
    struct fn_menu_header *view=&option_page;
    const u32 *stock=(const u32 *)Z72_SETUP_MENU;
    const u32 *title=(const u32 *)WORD(0xb18545fcu+8);
    for (u32 i=0;i<6;++i) view->header[i]=stock[i];
    for (u32 i=0;i<24;++i) view->title[i]=title[i];
    view->title[1]=1;
    view->header[2]=(u32)view->title;
    view->header[3]=(u32)option_rows;
    view->header[4]=(u32)option_maps;
    for (u32 i=0;i<5;++i) view->callbacks[i]=WORD(0x10969c14u+i*4);
    view->callbacks[0]=(u32)option_focus;
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    for (u32 row=0;row<OPTION_ROWS;++row) {
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=option_events[row][i];
            for (u32 j=0;j<4;++j) entry[j]=events[4*i+j];
            if (entry[0]==0x257 || entry[0]==0x25c || entry[0]==0x27d) {
                entry[1]=(u32)option_pick;
                entry[2]=0;
                entry[3]=0x431;
            } else if (entry[0]==0x252 || entry[0]==0x27f) {
                entry[1]=entry[2]=0;
                entry[3]=0x430;
            }
        }
        z72_f2_add_right(option_events[row],ROTATION_EVENTS,(u32)option_pick,0x431);
        option_maps[row]=(u32)option_events[row];
    }
    return (struct z72_menu_page){view->header,view->callbacks};
}

const struct z72_f2_action z72_fn_action={
    .prepare_choice=prepare,.target=target,.save=save,.icon=icon,.name=name,
    .buttons=((1u<<Z72_F2_EXTRA_BUTTONS)-1u)<<Z72_F2_NATIVE_BUTTONS
};

const struct z72_f2_stock_menu z72_fn_menu={
    .action=&z72_fn_action,.choice=stock_choice,.index=assignment_index,.ready=z72_fn_ready
};
