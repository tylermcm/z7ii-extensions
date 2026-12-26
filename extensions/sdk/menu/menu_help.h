/* SPDX-License-Identifier: MIT */
#ifndef Z72_MENU_HELP_H
#define Z72_MENU_HELP_H
#include "z72.h"

enum {
    Z72_HELP_NONE=0xffffu, Z72_HELP_EXTRA_EVENTS=1u,
    Z72_HELP_LIST_EVENT=0x252u, Z72_HELP_PAGE_EVENT=0x27fu,
    Z72_HELP_END_EVENT=0x31au, Z72_HELP_STYLE_TEMPLATE=0x56eu,
    Z72_LABEL_STYLE_HELP=0xffu
};

static const z72_u32 z72_help_list_route[]={Z72_HELP_LIST_EVENT,0x1063af3bu,0x1063af95u,0x430u};
static const z72_u32 z72_help_page_route[]={Z72_HELP_PAGE_EVENT,0x1063af39u,0x1063afcbu,6u};

/* Setup and Photo forward ? through 0x252. The Movie template already has
 * a direct 0x27f route. Publish the help labels only after the map can open it. */
static inline int z72_menu_help_bind(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                     z72_u32 capacity,z72_u32 body,z72_u32 title)
{
    if (!events || count>capacity || !body || body>=Z72_HELP_NONE || !title || title>=Z72_HELP_NONE)
        return 0;
    z72_u32 *list=0,*page=0,end=0;
    for (;end<count && events[end][0]!=Z72_HELP_END_EVENT;++end) {
        if (events[end][0]==Z72_HELP_LIST_EVENT) list=events[end];
        if (events[end][0]==Z72_HELP_PAGE_EVENT) page=events[end];
    }
    if (end==count || (!page && (!list || end+1u>=capacity))) return 0;
    if (!page) {
        for (z72_u32 i=0;i<4;++i) events[end+1u][i]=events[end][i];
        page=events[end];
    }
    for (z72_u32 i=0;i<4;++i) {
        if (list) list[i]=z72_help_list_route[i];
        page[i]=z72_help_page_route[i];
    }
    row[1]=body;
    row[2]=title;
    return 1;
}

/* Check both stock routes before installing them on an extension row.
 * Capacity is what the map storage holds, at least count. */
static inline void z72_menu_row_help(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                     z72_u32 capacity,z72_u32 body,z72_u32 title)
{
    /* The native label lookup substitutes label zero at or beyond this limit. */
    z72_u32 limit=*(const volatile z72_u32 *)0xb1810798u;
    if (body>=limit || title>=limit) return;
    const z72_u32 *stock_list=(const z72_u32 *)0x1180b918u;
    const z72_u32 *stock_page=(const z72_u32 *)0x117ef188u;
    for (z72_u32 i=0;i<4;++i)
        if (stock_list[i]!=z72_help_list_route[i] || stock_page[i]!=z72_help_page_route[i]) return;
    z72_menu_help_bind(row,events,count,capacity,body,title);
}

/* Rows of a host list, whose maps keep Z72_HELP_EXTRA_EVENTS spare entries. */
static inline void z72_menu_root_help(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                      z72_u32 body,z72_u32 title)
{
    z72_menu_row_help(row,events,count,count+Z72_HELP_EXTRA_EVENTS,body,title);
}
#endif
