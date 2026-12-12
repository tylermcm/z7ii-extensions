/* SPDX-License-Identifier: MIT */
#ifndef Z72_MENU_HELP_H
#define Z72_MENU_HELP_H
#include "z72.h"

/* Nikon's help screen (the ? key) for module rows, C 1.70.
 *
 * A menu row's words 1 and 2 are the label IDs of its help text and help
 * title; 0xffff means the row has none (no ? icon, nothing to show). When
 * Nikon opens its help page (kind 2, page 6) it copies both words from the
 * focused row of the current page and draws them with its own renderer, so
 * a module row only needs label IDs and the stock key route in its event map:
 *
 *  - event 0x27f has a no-op handler and destination page 6, the help page
 *    itself. Every stock row with help has it just before the 0x31a end
 *    marker; rows without help (such as Silent photography or Firmware
 *    version, the templates module rows copy) do not;
 *  - top-level lists (Setup, Photo, Custom, Playback, Movie) also have event
 *    0x252, which calls 0x1063af3b to pass the ? key through the application
 *    task. Without the row's own 0x27f entry nothing opens.
 *
 * Help bodies are ordinary feature labels with explicit line breaks, in the
 * Nikon help text style (Z72_LABEL_STYLE_HELP). Rows without help keep their
 * words and routes unchanged. A map copied from a row without help needs room
 * for Z72_HELP_EXTRA_EVENTS more entries. */
enum {
    Z72_HELP_NONE=0xffffu,
    Z72_HELP_LIST_EVENT=0x252u,
    Z72_HELP_PAGE_EVENT=0x27fu,
    Z72_HELP_PAGE=6u,
    Z72_HELP_END_EVENT=0x31au,
    Z72_HELP_ROUTES=2u,
    Z72_HELP_EXTRA_EVENTS=1u, /* The 0x27f entry a template map may lack. */
    /* label_styles value: use the stock help text style for this label. */
    Z72_LABEL_STYLE_HELP=0xffu,
    Z72_HELP_STYLE_TEMPLATE=0x56eu /* "Set the camera clock..." */
};

struct z72_menu_help_route { z72_u32 event,handler,enabled,destination; };

/* Stock routes, verified against Nikon's own maps by z72_menu_help_ready(). */
#define Z72_MENU_HELP_ROUTES { \
    {Z72_HELP_LIST_EVENT,0x1063af3bu,0x1063af95u,0x430u}, \
    {Z72_HELP_PAGE_EVENT,0x1063af39u,0x1063afcbu,Z72_HELP_PAGE} }

static inline void z72_menu_help_route_put(z72_u32 event[4],const struct z72_menu_help_route *route)
{
    event[0]=route->event;
    event[1]=route->handler;
    event[2]=route->enabled;
    event[3]=route->destination;
}

/* Pure part: set the help words, restore the help routes the map lists, and
 * add the help page route (0x27f) before the end marker if it is missing and
 * capacity (entries the map storage holds) leaves room, as on stock rows with
 * help. count limits the scan for the end marker. body==0 leaves both the row
 * and the map untouched. Returns the number of routes restored or added. */
static inline z72_u32 z72_menu_help_set(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                        z72_u32 capacity,z72_u32 body,z72_u32 title,
                                        const struct z72_menu_help_route *routes)
{
    if (!body || body>=Z72_HELP_NONE) return 0;
    row[1]=body;
    row[2]=title;
    z72_u32 restored=0,page=0,end=0;
    for (;events && end<count && events[end][0]!=Z72_HELP_END_EVENT;++end)
        for (z72_u32 r=0;r<Z72_HELP_ROUTES;++r)
            if (events[end][0]==routes[r].event) {
                z72_menu_help_route_put(events[end],&routes[r]);
                page|=routes[r].event==Z72_HELP_PAGE_EVENT;
                ++restored;
            }
    if (events && !page && end<count && end+1<capacity) {
        for (z72_u32 c=0;c<4;++c) events[end+1][c]=events[end][c];
        for (z72_u32 r=0;r<Z72_HELP_ROUTES;++r)
            if (routes[r].event==Z72_HELP_PAGE_EVENT) z72_menu_help_route_put(events[end],&routes[r]);
        ++restored;
    }
    return restored;
}

#ifndef Z72_MENU_HELP_PURE /* Host tests build the pure part only. */
/* The stock Setup list map (row 13) and the Airplane mode choice map
 * (rows 12 and 14) must still hold exactly these routes. */
static inline int z72_menu_help_ready(void)
{
    static const struct z72_menu_help_route routes[Z72_HELP_ROUTES]=Z72_MENU_HELP_ROUTES;
    const z72_u32 *list=(const z72_u32 *)0x1180b848u+13*4;
    const z72_u32 *choice=(const z72_u32 *)(*(const volatile z72_u32 *)0x118111bcu);
    const z72_u32 *checks[3]={list,choice+12*4,choice+14*4};
    const z72_u32 which[3]={0,0,1};
    for (z72_u32 i=0;i<3;++i)
        for (z72_u32 c=0;c<4;++c)
            if (checks[i][c]!=(&routes[which[i]].event)[c]) return 0;
    return 1;
}

/* Give one module row Nikon's help. body/title are absolute label IDs;
 * body==0 means no help. Does nothing if the firmware routes differ. */
static inline void z72_menu_row_help(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                     z72_u32 capacity,z72_u32 body,z72_u32 title)
{
    static const struct z72_menu_help_route routes[Z72_HELP_ROUTES]=Z72_MENU_HELP_ROUTES;
    if (body && z72_menu_help_ready()) z72_menu_help_set(row,events,count,capacity,body,title,routes);
}

/* Routes only, for host lists whose row words are set by the feature binder.
 * count: entries copied from the template map; capacity: entries stored. */
static inline void z72_menu_help_routes(z72_u32 (*events)[4],z72_u32 count,z72_u32 capacity)
{
    static const struct z72_menu_help_route routes[Z72_HELP_ROUTES]=Z72_MENU_HELP_ROUTES;
    z72_u32 row[7];
    if (z72_menu_help_ready()) z72_menu_help_set(row,events,count,capacity,1u,1u,routes);
}
#endif
#endif
