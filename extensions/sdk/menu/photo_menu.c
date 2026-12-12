/* SPDX-License-Identifier: MIT */
#include "photo_menu.h"
#include "feature_labels.h"
#include "setup_switch.h"
#include "menu_placement.h"
#include "menu_help.h"

typedef z72_u32 u32;
enum {
    HEADER=0xb18556dcu, PAGE=0xb2bb7e14u, STOCK_ROWS=36, EVENTS=107,
    LAST_MAP=0x118707f4u, FIRST_ID=0x3320u
};

static struct {
    u32 rows[STOCK_ROWS+Z72_FEATURE_COUNT][7],maps[STOCK_ROWS+Z72_FEATURE_COUNT];
    u32 events[Z72_FEATURE_COUNT][EVENTS+Z72_HELP_EXTRA_EVENTS][4],added;
} photo;

static void copy(void *dst,const void *src,u32 bytes)
{
    Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32)(dst,src,bytes);
}

int z72_photo_menu_prepare(z72_open_setup_choice open,struct z72_menu_page *first)
{
    photo.added=z72_placement_count(Z72_HOST_PHOTO);
    if (!photo.added) return 1;

    const u32 *h=(const u32 *)HEADER;
    if (Z72_SWITCH_WORD(PAGE)!=0x00460002u || Z72_SWITCH_WORD(PAGE+0x28)!=HEADER ||
        Z72_SWITCH_WORD(PAGE+4)!=Z72_SWITCH_WORD(SETUP_PAGE+4) ||
        h[0]!=0x1003u || h[1]!=0x1187c3d0u || h[3]!=0x11820628u ||
        h[4]!=0x11872874u || h[5]!=0x80024u) return 0;
    const u32 (*rows)[7]=(const u32 (*)[7])h[3];
    const u32 *maps=(const u32 *)h[4];
    if (rows[STOCK_ROWS-1][0]!=0x669u || maps[STOCK_ROWS-1]!=LAST_MAP ||
        Z72_SWITCH_WORD(LAST_MAP+(EVENTS-1)*16u)!=0x31au) return 0;

    z72_placement_copy_stock(Z72_HOST_PHOTO,photo.rows,photo.maps,rows,maps,STOCK_ROWS);
    for (u32 i=0;i<photo.added;++i) {
        struct z72_placed_row p=z72_placement_row(Z72_HOST_PHOTO,i);
        const struct z72_feature_setup *s=z72_feature_registry[p.feature]->setup;
        const u32 row=p.row;
        copy(photo.rows[row],rows[STOCK_ROWS-1],sizeof(*rows));
        photo.rows[row][5]=s->value();
        photo.rows[row][6]=p.id;
        photo.maps[row]=(u32)photo.events[i];
        copy(photo.events[i],(const void *)LAST_MAP,EVENTS*sizeof(photo.events[i][0]));
        for (u32 n=0;n<EVENTS;++n) {
            u32 *event=photo.events[i][n];
            if (event[0]==0x257 || event[0]==0x25c || event[0]==0x270 || event[0]==0x27d) {
                event[1]=(u32)s->open;
                event[3]=0x430;
            }
        }
        if (s->help) z72_menu_help_routes(photo.events[i],EVENTS,EVENTS+Z72_HELP_EXTRA_EVENTS);
    }
    struct z72_menu_page entry=z72_placement_bind(Z72_HOST_PHOTO,photo.rows,open);
    if (!first->header) *first=entry;
    return 1;
}

void z72_photo_menu_publish(void)
{
    if (!photo.added) return;
    Z72_SWITCH_WORD(HEADER+12)=(u32)photo.rows;
    Z72_SWITCH_WORD(HEADER+16)=(u32)photo.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    Z72_SWITCH_WORD(HEADER+20)=0x80000u+STOCK_ROWS+photo.added;
}

void z72_photo_menu_refresh_status(const struct z72_feature_setup *setup)
{
    z72_placement_refresh(setup);
}
