/* SPDX-License-Identifier: MIT */
#include "playback_menu.h"
#include "feature_labels.h"
#include "setup_switch.h"
#include "menu_placement.h"
#include "menu_help.h"

typedef z72_u32 u32;
enum { ROOT=0xb1853984u, PAGE=0xb2bb7524u, STOCK_ROWS=11u, AFTER_ROTATE_TALL=8u };
static struct z72_menu_storage playback_menu;
static u32 added_count;

int z72_playback_menu_prepare(z72_open_setup_choice open,struct z72_menu_page *first)
{
    added_count=z72_placement_count(Z72_HOST_PLAYBACK);
    if (!added_count) return 1;
    const u32 *header=(const u32 *)ROOT,*maps=(const u32 *)0x117c3464u;
    const u32 (*rows)[7]=(const u32 (*)[7])0x117bae48u;
    if (header[0]!=0x1002u || header[3]!=(u32)rows || header[4]!=(u32)maps || header[5]!=0x8000bu ||
        Z72_SWITCH_WORD(PAGE)!=0x00120002u ||
        Z72_SWITCH_WORD(PAGE+0x28)!=ROOT || Z72_SWITCH_WORD(PAGE+4)!=Z72_SWITCH_WORD(SETUP_PAGE+4) ||
        Z72_SWITCH_WORD(0x1180b848u+16*(Z72_MENU_EVENTS-1))!=0x31au) return 0;
    z72_placement_copy_stock(Z72_HOST_PLAYBACK,playback_menu.rows,playback_menu.maps,rows,maps,STOCK_ROWS);
    for (u32 i=0;i<added_count;++i) {
        struct z72_placed_row p=z72_placement_row(Z72_HOST_PLAYBACK,i);
        const struct z72_feature_setup *s=z72_feature_registry[p.feature]->setup;
        z72_menu_prepare_row(&playback_menu,p.row,i,s->open,s->value());
        u32 *item=playback_menu.rows[p.row];
        item[1]=item[2]=0xffff;
        item[3]=0;
        item[6]=p.id;
        if (s->help) z72_menu_help_routes(playback_menu.events[i],Z72_MENU_EVENTS,Z72_MENU_EVENTS+Z72_HELP_EXTRA_EVENTS);
    }
    struct z72_menu_page page=z72_placement_bind(Z72_HOST_PLAYBACK,playback_menu.rows,open);
    if (!first->header) *first=page;
    return 1;
}

void z72_playback_menu_publish(void)
{
    if (!added_count) return;
    Z72_SWITCH_WORD(ROOT+12)=(u32)playback_menu.rows;
    Z72_SWITCH_WORD(ROOT+16)=(u32)playback_menu.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    Z72_SWITCH_WORD(ROOT+20)=0x80000u+STOCK_ROWS+added_count;
}

void z72_playback_switch_status(u32 *cell,u32 row,u32 enabled)
{
    setup_switch_update_status(PAGE,cell,row,enabled);
}
