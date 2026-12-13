/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "feature_labels.h"
#include "setup_switch.h"
#include "movie_menu.h"
#include "movie_options.h"
#include "menu_placement.h"
#include "menu_help.h"

typedef z72_u32 u32;
enum {
    MOVIE_HEADER=0xb1852724u, MOVIE_PAGE=0xb2bb9d88u,
    STOCK_ROWS=29, INSERT_ROW=7,
    ROOT_EVENTS=58
};

/* The root rows and event maps live until power-off. */
static struct {
    u32 rows[STOCK_ROWS+Z72_FEATURE_COUNT][7],maps[STOCK_ROWS+Z72_FEATURE_COUNT];
    u32 events[Z72_FEATURE_COUNT][ROOT_EVENTS+Z72_HELP_EXTRA_EVENTS][4];
    u32 added;
} movie;

int z72_movie_menu_prepare(struct z72_menu_page *first)
{
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature_setup *setup=z72_feature_registry[i]->setup;
        if (setup && setup->options &&
            ((setup->group!=Z72_MOVIE_GROUP && setup->group!=Z72_MOVIE_BOTTOM_GROUP) ||
             !z72_movie_options_valid(setup->options))) return 0;
    }
    /* Rows go where the placement table puts them (Nikon's own spot, else
     * the group's top or bottom boundary). */
    movie.added=z72_placement_count(Z72_HOST_MOVIE);
    if (!movie.added) return 1;
    const u32 *root=(const u32 *)MOVIE_HEADER;
    if (Z72_SWITCH_WORD(MOVIE_PAGE)!=0xfd0002u || Z72_SWITCH_WORD(MOVIE_PAGE+0x28)!=MOVIE_HEADER ||
        root[3]!=0x11766f68u || root[4]!=0x1178a3acu || root[5]!=0x8001du ||
        Z72_SWITCH_WORD(MOVIE_PAGE+4)!=Z72_SWITCH_WORD(SETUP_PAGE+4)) return 0;
    const u32 (*rows)[7]=(const u32 (*)[7])root[3];
    const u32 *maps=(const u32 *)root[4];
    if (maps[INSERT_ROW-1]!=0x1176c51cu ||
        Z72_SWITCH_WORD(maps[INSERT_ROW-1]+16*(ROOT_EVENTS-1))!=0x31a) return 0;
    void *(*copy)(void *,const void *,u32)=(void *)0x10360facu;
    z72_placement_copy_stock(Z72_HOST_MOVIE,movie.rows,movie.maps,rows,maps,STOCK_ROWS);
    for (u32 i=0;i<movie.added;++i) {
        struct z72_placed_row p=z72_placement_row(Z72_HOST_MOVIE,i);
        const struct z72_feature_setup *s=z72_feature_registry[p.feature]->setup;
        const u32 row=p.row;
        u32 *item=movie.rows[row];
        copy(item,rows[INSERT_ROW-1],sizeof(rows[0]));
        item[1]=item[2]=0xffff;
        item[5]=s->value();
        item[6]=p.id;
        copy(movie.events[i],(const void *)maps[INSERT_ROW-1],ROOT_EVENTS*sizeof(movie.events[i][0]));
        for (u32 n=0;n<ROOT_EVENTS;++n) {
            u32 *event=movie.events[i][n];
            if (event[0]==0x257 || event[0]==0x25c || event[0]==0x270 || event[0]==0x27d) {
                event[1]=(u32)s->open;
                event[3]=0x430u;
            }
        }
        if (s->help) z72_menu_help_routes(movie.events[i],ROOT_EVENTS,ROOT_EVENTS+Z72_HELP_EXTRA_EVENTS);
        movie.maps[row]=(u32)movie.events[i];
    }
    /* Children open through the setup menu's choice slot: the former type-2
     * ID 1088 resolves into the playback Picture Control text table. */
    struct z72_menu_page entry=z72_placement_bind(Z72_HOST_MOVIE,movie.rows,z72_setup_menu_open);
    if (!first->header) *first=entry;
    return 1;
}

void z72_movie_menu_publish(void)
{
    if (!movie.added) return;
    Z72_SWITCH_WORD(MOVIE_HEADER+12)=(u32)movie.rows;
    Z72_SWITCH_WORD(MOVIE_HEADER+16)=(u32)movie.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    Z72_SWITCH_WORD(MOVIE_HEADER+20)=0x80000u+STOCK_ROWS+movie.added;
}

void z72_movie_menu_row_status(u32 *cell,u32 row,u32 value)
{
    setup_set_row_status(MOVIE_PAGE,cell,row,value);
}

void z72_movie_menu_refresh_status(const struct z72_feature_setup *setup)
{
    if (setup->options) {
        z72_movie_options_refresh(setup->options);
        return;
    }
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        if (z72_feature_registry[i]->setup!=setup) continue;
        const u32 row=z72_placement_feature_row(i);
        if (row<STOCK_ROWS+movie.added) z72_movie_menu_row_status(&movie.rows[row][5],row,setup->value());
        return;
    }
}

void z72_movie_menu_switch_status(u32 *cell,u32 row,u32 enabled)
{
    setup_switch_update_status(MOVIE_PAGE,cell,row,enabled);
}
