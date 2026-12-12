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
 *  - top-level lists (Setup, Photo, Custom, Playback, Movie): event 0x252
 *    calls 0x1063af3b, which asks the application task to open help;
 *  - child lists (independent pages copied from Airplane mode): event 0x27f
 *    has a no-op handler and destination page 6, the help page itself.
 *
 * Help bodies are ordinary feature labels with explicit line breaks, in the
 * Nikon help text style (Z72_LABEL_STYLE_HELP). Rows without help keep their
 * words and routes unchanged. */
enum {
    Z72_HELP_NONE=0xffffu,
    Z72_HELP_LIST_EVENT=0x252u,
    Z72_HELP_PAGE_EVENT=0x27fu,
    Z72_HELP_PAGE=6u,
    Z72_HELP_END_EVENT=0x31au,
    Z72_HELP_ROUTES=2u,
    /* label_styles value: use the stock help text style for this label. */
    Z72_LABEL_STYLE_HELP=0xffu,
    Z72_HELP_STYLE_TEMPLATE=0x56eu /* "Set the camera clock..." */
};

struct z72_menu_help_route { z72_u32 event,handler,enabled,destination; };

/* Stock routes, verified against Nikon's own maps by z72_menu_help_ready(). */
#define Z72_MENU_HELP_ROUTES { \
    {Z72_HELP_LIST_EVENT,0x1063af3bu,0x1063af95u,0x430u}, \
    {Z72_HELP_PAGE_EVENT,0x1063af39u,0x1063afcbu,Z72_HELP_PAGE} }

/* Pure part: set the help words and restore the help routes the map already
 * lists (a map without such an event gets none added). body==0 leaves both the
 * row and the map untouched. Returns the number of routes restored. */
static inline z72_u32 z72_menu_help_set(z72_u32 row[7],z72_u32 (*events)[4],z72_u32 count,
                                        z72_u32 body,z72_u32 title,
                                        const struct z72_menu_help_route *routes)
{
    if (!body || body>=Z72_HELP_NONE) return 0;
    row[1]=body;
    row[2]=title;
    z72_u32 restored=0;
    for (z72_u32 i=0;events && i<count && events[i][0]!=Z72_HELP_END_EVENT;++i)
        for (z72_u32 r=0;r<Z72_HELP_ROUTES;++r)
            if (events[i][0]==routes[r].event) {
                events[i][1]=routes[r].handler;
                events[i][2]=routes[r].enabled;
                events[i][3]=routes[r].destination;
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
                                     z72_u32 body,z72_u32 title)
{
    static const struct z72_menu_help_route routes[Z72_HELP_ROUTES]=Z72_MENU_HELP_ROUTES;
    if (body && z72_menu_help_ready()) z72_menu_help_set(row,events,count,body,title,routes);
}

/* Routes only, for host lists whose row words are set by the feature binder. */
static inline void z72_menu_help_routes(z72_u32 (*events)[4],z72_u32 count)
{
    static const struct z72_menu_help_route routes[Z72_HELP_ROUTES]=Z72_MENU_HELP_ROUTES;
    z72_u32 row[7];
    if (z72_menu_help_ready()) z72_menu_help_set(row,events,count,1u,1u,routes);
}
#endif
#endif
