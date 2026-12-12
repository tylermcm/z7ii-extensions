/* SPDX-License-Identifier: MIT. Independent owner-fork C 1.70 binding.
 * All a..g entries share one native list; a/d/f are logical hosts. Stock
 * controls keep their IDs/maps. Added controls have unique existing module IDs
 * so Nikon's pressed look never lands on the last stock item of a group. */
#include "custom_menu.h"
#include "menu_placement.h"
#include "native_code_images.h"
#include "setup_switch.h"
typedef z72_u32 u32;
enum { HEADER=0xb1850564u, PAGE=0xb2bbad00u, STOCK=61, CALLBACKS=0x10968954u };
static struct {
    u32 rows[STOCK+Z72_FEATURE_COUNT][7],maps[STOCK+Z72_FEATURE_COUNT];
    u32 events[Z72_FEATURE_COUNT][Z72_MENU_EVENTS][4],callbacks[5],added,ready;
} custom;

int z72_custom_menu_available(void) { return custom.ready; }

void z72_custom_menu_probe(void)
{
    const u32 *h=(const u32 *)HEADER,*page=(const u32 *)PAGE;
    const u32 (*rows)[7]=(const u32 (*)[7])0x116e0130u;
    custom.ready=0;
    if (h[0]!=0x1200 || h[1]!=0x1187c3d0 || h[2]!=0x116d8978 ||
        h[3]!=(u32)rows || h[4]!=0x1171e4e8 || h[5]!=0x8003d ||
        page[0]!=0x1570002 || page[4]!=CALLBACKS || page[10]!=HEADER ||
        rows[11][0]!=0x52c || rows[11][6]!=0x1cc1 ||
        rows[32][0]!=0x708 || rows[32][6]!=0x1ccd ||
        rows[51][0]!=0x7f9 || rows[51][6]!=0x1e89 ||
        Z72_SWITCH_WORD(CALLBACKS)!=0x106bdbe9 || Z72_SWITCH_WORD(CALLBACKS+16)!=0x106be119) return;
    custom.ready=z72_code_images_prepare();
}

static u32 host_number(u32 host,u32 ordinal)
{
    /* Display order, not registry order, assigns the next free Nikon code. */
    const struct z72_placed_row selected=z72_placement_row(host,ordinal);
    u32 number=host==Z72_HOST_A ? 13 : host==Z72_HOST_D ? 15 : 13;
    for (u32 j=0;j<z72_placement_count(host);++j)
        if (z72_placement_row(host,j).row<selected.row) ++number;
    return number;
}

static void title(const u32 *page)
{
    const unsigned short *focus=(const unsigned short *)((const unsigned char *)page+0x16);
    u32 selected=focus[0]+focus[1];
    for (u32 host=Z72_HOST_A;host<=Z72_HOST_F;++host)
        for (u32 i=0;i<z72_placement_count(host);++i) if (z72_placement_row(host,i).row==selected) {
            u32 group=host==Z72_HOST_A ? 0 : host==Z72_HOST_D ? 3 : 5;
            Z72_SWITCH_CALL(0x106bda8bu,void,const u32 *,u32)(page,group);
            return;
        }
}

static u32 enter(const u32 *page)
{
    u32 result=Z72_SWITCH_CALL(0x106bdbe9u,u32,const u32 *)(page);
    title(page);
    return result;
}

static u32 paint(const u32 *page)
{
    u32 result=Z72_SWITCH_CALL(0x106be119u,u32,const u32 *)(page);
    if (!page[9]) return result;
    title(page);
    u32 theme=Z72_SWITCH_CALL(0x1063619du,u32,u32)(page[3]) ? 0 : 1;
    for (u32 host=Z72_HOST_A;host<=Z72_HOST_F;++host) {
        u32 color=Z72_SWITCH_CALL(0x106ce8bfu,u32,u32,u32)(host==Z72_HOST_A ? 0x1d : host==Z72_HOST_D ? 0x20 : 0x22,theme);
        for (u32 i=0;i<z72_placement_count(host);++i) {
            struct z72_placed_row p=z72_placement_row(host,i);
            const struct z72_feature_setup *s=z72_feature_registry[p.feature]->setup;
            u32 changed=s->value()==0xd2;
            if (p.feature==Z72_ID_z72_portrait_display) changed=!changed; /* native default On */
            u32 code=z72_code_image(host,host_number(host,i),changed);
            u32 pool=page[9];
            if (!Z72_SWITCH_CALL(0x1063464fu,u32,u32,u32,u32)(pool,p.row,3)) continue;
            u32 widget=Z72_SWITCH_CALL(0x1063466du,u32,u32,u32,u32)(pool,p.row,3);
            if (widget && code) {
                Z72_SWITCH_CALL(0x106361cdu,void,u32,u32)(widget,code);
                Z72_SWITCH_WORD(widget+0x38)=color;
            }
        }
    }
    return result;
}

int z72_custom_menu_prepare(z72_open_setup_choice open,struct z72_menu_page *first)
{
    custom.added=0;
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h) custom.added+=z72_placement_count(h);
    if (!custom.added) return 1;
    if (!custom.ready) return 0;
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h)
        for (u32 i=0;i<z72_placement_count(h);++i)
            if (!z72_code_image(h,host_number(h,i),0)) return 0;
    z72_placement_copy_stock(Z72_HOST_A,custom.rows,custom.maps,
        (const u32 (*)[7])0x116e0130u,(const u32 *)0x1171e4e8u,STOCK);
    u32 ordinal=0;
    /* z72_menu_prepare_row uses the vetted Setup map, as Playback does. */
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h) {
        for (u32 i=0;i<z72_placement_count(h);++i) {
            struct z72_placed_row p=z72_placement_row(h,i);
            const struct z72_feature_setup *s=z72_feature_registry[p.feature]->setup;
            const u32 *template=(const u32 *)0x117d2e48u+41*7;
            for (u32 c=0;c<7;++c) custom.rows[p.row][c]=template[c];
            custom.rows[p.row][3]=1;
            custom.rows[p.row][5]=s->value();
            custom.rows[p.row][6]=p.id;
            const u32 (*events)[4]=(const u32 (*)[4])0x1180b848u;
            for (u32 e=0;e<Z72_MENU_EVENTS;++e) {
                u32 *dest=custom.events[ordinal][e];
                for (u32 c=0;c<4;++c) dest[c]=events[e][c];
                if (dest[0]==0x257 || dest[0]==0x25c || dest[0]==0x270 || dest[0]==0x27d) {
                    dest[1]=(u32)s->open; dest[2]=0; dest[3]=0x430;
                } else if (dest[1]!=0x1063aea9 && dest[1]!=0x1063aeb5 && dest[1]!=0x1063aec1 &&
                           dest[1]!=0x1063aec5 && dest[1]!=0x1063aec7 && dest[1]!=0x1063aeed) {
                    dest[1]=dest[2]=0; dest[3]=dest[3]==0x431 ? 0x431 : 0x430;
                }
            }
            custom.maps[p.row]=(u32)custom.events[ordinal++];
        }
        struct z72_menu_page p=z72_placement_bind(h,custom.rows,open);
        if (!first->header) *first=p;
        for (u32 i=0;i<z72_placement_count(h);++i) custom.rows[z72_placement_row(h,i).row][4]|=0x800;
    }
    for (u32 i=0;i<5;++i) custom.callbacks[i]=Z72_SWITCH_WORD(CALLBACKS+i*4);
    custom.callbacks[0]=(u32)enter;
    custom.callbacks[4]=(u32)paint;
    return 1;
}

void z72_custom_menu_publish(void)
{
    if (!custom.added) return;
    Z72_SWITCH_WORD(HEADER+12)=(u32)custom.rows;
    Z72_SWITCH_WORD(HEADER+16)=(u32)custom.maps;
    Z72_SWITCH_WORD(PAGE+16)=(u32)custom.callbacks;
    __asm__ volatile("dmb sy" ::: "memory");
    Z72_SWITCH_WORD(HEADER+20)=0x80000+STOCK+custom.added;
}
