/* SPDX-License-Identifier: MIT. Independent owner-fork C 1.70 page titles.
 * A page header's word 2 points at its title layout: 8-word widget entries
 * ending in an entry whose first six words are zero. Text entries have kind 1,
 * images kind 4: {resource,kind,visible,0,y<<16|x,h<<16|w,color,id<<16}.
 * Nikon's Custom pages put the code image at x 0x4e and the title text at
 * x 0x74; Setup-style pages put the text at x 0x4e and have no code. */
#ifndef Z72_MENU_TITLE_H
#define Z72_MENU_TITLE_H
#include "menu.h"

enum { Z72_TITLE_ENTRIES=10, Z72_TITLE_CODE_ID=0x7dc };

/* Entries before the terminator, or max when there is none within max. */
static inline z72_u32 z72_title_length(const z72_u32 (*title)[8],z72_u32 max)
{
    for (z72_u32 e=0;e<max;++e) {
        const z72_u32 *w=title[e];
        if (!w[0] && !w[1] && !w[2] && !w[3] && !w[4] && !w[5]) return e;
    }
    return max;
}

/* Copy a layout and its terminator. Returns the entry count, 0 if unusable. */
static inline z72_u32 z72_title_copy(z72_u32 dest[][8],const z72_u32 (*src)[8],z72_u32 max)
{
    const z72_u32 n=z72_title_length(src,max);
    if (!n || n>=max) return 0;
    for (z72_u32 e=0;e<=n;++e)
        for (z72_u32 c=0;c<8;++c) dest[e][c]=src[e][c];
    return n;
}

/* Setup-style module page title -> Nikon Custom page title: move the title
 * text right and add the code image (Nikon's geometry) after the existing
 * entries, so the widget indices modules look up stay unchanged. dest holds
 * max+1 entries. Returns 1 when built. */
static inline int z72_title_add_code(z72_u32 dest[][8],const z72_u32 (*src)[8],z72_u32 max,
                                     z72_u32 image,z72_u32 color)
{
    const z72_u32 n=z72_title_copy(dest,src,max);
    if (!n || !image) return 0;
    z72_u32 text=n;
    for (z72_u32 e=0;e<n;++e) if (dest[e][1]==1 && dest[e][4]==0x8004e) { text=e; break; }
    if (text==n) return 0;
    for (z72_u32 c=0;c<8;++c) dest[n+1][c]=dest[n][c];
    dest[text][4]=0x80074;
    const z72_u32 code[8]={image,4,1,0,0xa004e,0x2e0072,color,(z72_u32)Z72_TITLE_CODE_ID<<16};
    for (z72_u32 c=0;c<8;++c) dest[n][c]=code[c];
    return 1;
}
#endif
