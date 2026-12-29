/* SPDX-License-Identifier: MIT. Preserve a module child's root Back route.
 * Only the generic leave events are replaced. Deeper pages retain their own
 * callbacks. Used on owned RAM headers with the SDK's 16- or 17-event row maps. */
#ifndef Z72_MENU_CHILD_H
#define Z72_MENU_CHILD_H
#include "setup_switch.h"
/* Module row maps end with event 0x31a: after ROTATION_EVENTS entries for
 * pages built from the Setup choice map, one later for pages that append an
 * event (Composition reference). */
enum { Z72_CHILD_EVENTS=ROTATION_EVENTS+4 };
struct z72_menu_back_patch {
    const z72_u32 *header,*source; /* The list, and its own row maps. */
    z72_u32 rows;                  /* Rows copied so far. */
    z72_u32 maps[8],events[8][Z72_CHILD_EVENTS][4];
};
static inline z72_u32 z72_menu_child_events(const z72_u32 (*events)[4])
{
    for (z72_u32 i=ROTATION_EVENTS-1;i<Z72_CHILD_EVENTS;++i) if (events[i][0]==0x31a) return i+1;
    return 0;
}
static inline int z72_menu_patch_back_events(struct z72_menu_back_patch *patch,const z72_u32 *header,
                                           z72_menu_callback back,int every_leave)
{
    const z72_u32 count=header[5]&0xffff;
    if (!count || count>8 || (patch->header && patch->header!=header)) return 0;
    /* One list can be opened with more rows later (monitor and viewfinder displays). */
    const z72_u32 first=patch->rows;
    const z72_u32 *maps=patch->header ? patch->source : (const z72_u32 *)header[4];
    if (count<=first) {
        /* Again after z72_menu_restore_back(). */
        if (header[4]==(z72_u32)patch->source) ((z72_u32 *)header)[4]=(z72_u32)patch->maps;
        return 1;
    }
    for (z72_u32 row=first;row<count;++row)
        if (!z72_menu_child_events((const z72_u32 (*)[4])maps[row])) return 0;
    for (z72_u32 row=first;row<count;++row) {
        const z72_u32 (*events)[4]=(const z72_u32 (*)[4])maps[row];
        const z72_u32 n=z72_menu_child_events(events);
        for (z72_u32 i=0;i<n;++i) {
            z72_u32 *e=patch->events[row][i];
            for (z72_u32 c=0;c<4;++c) e[c]=events[i][c];
            if ((e[0]==0x256 || e[0]==0x271 || e[0]==0x2cf || e[0]==0x27f) && (every_leave || e[3]==0x431)) {
                e[1]=(z72_u32)back; e[2]=0; e[3]=0x430;
            }
        }
        patch->maps[row]=(z72_u32)patch->events[row];
    }
    patch->header=header; patch->source=maps; patch->rows=count;
    __asm__ volatile("dmb sy" ::: "memory");
    ((z72_u32 *)header)[4]=(z72_u32)patch->maps;
    return 1;
}
static inline int z72_menu_patch_back(struct z72_menu_back_patch *patch,const z72_u32 *header,
                                    z72_menu_callback back)
{
    return z72_menu_patch_back_events(patch,header,back,0);
}
/* Nested module pages (a child of a module list on the same borrowed slot):
 * every leave event returns one level, as the module's own sub-lists do. */
static inline int z72_menu_patch_nested_back(struct z72_menu_back_patch *patch,const z72_u32 *header,
                                           z72_menu_callback back)
{
    return z72_menu_patch_back_events(patch,header,back,1);
}
/* The page keeps its own Back until the next patch. */
static inline void z72_menu_restore_back(const struct z72_menu_back_patch *patch)
{
    if (patch->header[4]==(z72_u32)patch->maps) ((z72_u32 *)patch->header)[4]=(z72_u32)patch->source;
}
#endif
