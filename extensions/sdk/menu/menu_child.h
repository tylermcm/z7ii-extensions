/* SPDX-License-Identifier: MIT. Preserve a module child's root Back route.
 * Only the generic leave events are replaced. Deeper pages retain their own
 * callbacks. Used on owned RAM headers with the SDK's 16-event row maps. */
#ifndef Z72_MENU_CHILD_H
#define Z72_MENU_CHILD_H
#include "setup_switch.h"
struct z72_menu_back_patch {
    const z72_u32 *header;
    z72_u32 maps[8],events[8][ROTATION_EVENTS][4];
};
static inline int z72_menu_patch_back_events(struct z72_menu_back_patch *patch,const z72_u32 *header,
                                           z72_menu_callback back,int every_leave)
{
    if (patch->header==header) return 1;
    z72_u32 count=header[5]&0xffff;
    const z72_u32 *maps=(const z72_u32 *)header[4];
    if (!count || count>8 || patch->header) return 0;
    for (z72_u32 row=0;row<count;++row) {
        const z72_u32 (*events)[4]=(const z72_u32 (*)[4])maps[row];
        if (events[ROTATION_EVENTS-1][0]!=0x31a) return 0;
    }
    for (z72_u32 row=0;row<count;++row) {
        const z72_u32 (*events)[4]=(const z72_u32 (*)[4])maps[row];
        for (z72_u32 i=0;i<ROTATION_EVENTS;++i) {
            z72_u32 *e=patch->events[row][i];
            for (z72_u32 c=0;c<4;++c) e[c]=events[i][c];
            if ((e[0]==0x256 || e[0]==0x271 || e[0]==0x2cf || e[0]==0x27f) && (every_leave || e[3]==0x431)) {
                e[1]=(z72_u32)back; e[2]=0; e[3]=0x430;
            }
        }
        patch->maps[row]=(z72_u32)patch->events[row];
    }
    patch->header=header;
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
#endif
