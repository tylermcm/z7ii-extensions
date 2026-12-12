/* SPDX-License-Identifier: OFL-1.1 */
#ifndef Z72_HORIZON_TITLE_GLYPHS_H
#define Z72_HORIZON_TITLE_GLYPHS_H

#include "horizon_glyphs.h"

/* "Virtual horizon type": 水平仪类型 / 水平儀類型. The two instrument glyphs
 * are converted locally (horizon_glyphs.h); the others are Nikon's own C 1.70
 * outlines, referenced by address: 型 平 水 类 from the simplified CJK face
 * (0x109e2fe2), 類 from the traditional face (0x10972c2c). Sorted. */
static const struct z72_menu_glyph title_glyphs[]={
    {0x0000,207,0x109e2fe2u+0x10a52u},
    {0x4eea,sizeof(instrument_simplified),(z72_u32)instrument_simplified},
    {0x5100,sizeof(instrument_traditional),(z72_u32)instrument_traditional},
    {0x578b,273,0x10a22b44u},
    {0x5e73,162,0x10a1460bu},
    {0x6c34,245,0x10a1b568u},
    {0x7c7b,336,0x10a0e251u},
    {0x985e,532,0x109cba76u}
};

#endif
