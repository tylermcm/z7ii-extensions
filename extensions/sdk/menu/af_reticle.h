/* SPDX-License-Identifier: MIT */
#ifndef Z72_AF_RETICLE_H
#define Z72_AF_RETICLE_H

#include "live_hooks.h"

/* The photo f2 and movie g2 handlers share button 3 and assignment 0x2a.
 * Each caller checks its own live-view context and Auto-area AF selection. */
enum { Z72_SUB_SELECTOR_CENTER=3, Z72_SELECT_CENTER_POINT=0x2a };

static inline void z72_show_or_center_reticle(void)
{
    enum { TRACK_OK=0x1b, TRACK_MOVABLE=2, TRACK_CENTER=6 };
    z72_u32 state=((z72_u32 (*)(void))0x1061dcbfu)();
    if (state<=1u) {
        Z72_LIVE_KEY_NATIVE(TRACK_OK,0,0,0);
        return;
    }
    if (state!=TRACK_MOVABLE) return;

    /* Use the direction-key request (10553ce2..10553d7c). The initializer
     * supplies the live geometry. Auto-area uses command 6 for centering. */
    z72_u32 packet[0x54/4]={0};
    unsigned char *bytes=(unsigned char *)packet;
    ((void (*)(z72_u32 *))0x106b8de7u)(packet);
    bytes[0x19]=bytes[0x1a]=0;
    bytes[0x38]=TRACK_CENTER;
    packet[0x48/4]=1;
    if (((z72_u32 (*)(z72_u32 *))0x106b8c95u)(packet)) ((void (*)(void))0x1057fc1fu)();
}

#endif
