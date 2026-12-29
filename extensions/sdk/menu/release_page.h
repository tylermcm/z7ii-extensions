/* SPDX-License-Identifier: MIT */
#ifndef Z72_RELEASE_PAGE_H
#define Z72_RELEASE_PAGE_H
#include "display_state.h"

/* Both the i-menu app and the adjustment app host the C 1.70 release pages.
 * Include the app in the identity so a transition cannot look like a move. */
static inline z72_u32 z72_release_page(void)
{
    z72_u32 app=Z72_DISPLAY_BYTE(0xb1821b18u),page=Z72_DISPLAY_BYTE(0xb20327b4u);
    if (Z72_DISPLAY_WORD(0xb25519b8u) || page<0x2e || page>0x30) return 0;
    z72_u32 expected;
    if (app==3 || app==4) expected=0xb1821a08u;
    else if (app==0x10 || app==0x11) expected=0xb1823430u;
    else return 0;
    return Z72_DISPLAY_WORD(0xb202f728u+4*app)==expected ? (app<<8)|page : 0;
}
#endif
