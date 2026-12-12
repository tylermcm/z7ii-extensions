/* SPDX-License-Identifier: MIT */
#ifndef Z72_STOCK_VALUE_H
#define Z72_STOCK_VALUE_H
#include "features.h"
#include "setup_switch.h"

/* Stock Custom Settings items whose meaning a feature widens, such as module
 * guides on Framing grid display. C 1.70 list paint (0x106be119) looks each
 * stock control up by ID and sets widget 0 of its row from Nikon's own
 * setting, as an ID in Nikon's value-text table. A module value needs a
 * dynamic text slot instead, whose widget kind comes from row word 4 bit 3
 * when the page builds its widgets. So: before the page opens, point the
 * row at the feature's slot (or back to the stock words); after Nikon's
 * paint, put the slot back into the row's value widget. */
static inline const z72_u32 *z72_stock_value_row(const z72_u32 (*rows)[7],z72_u32 count,z72_u32 control)
{
    for (z72_u32 i=0;i<count;++i) if (rows[i][6]==control) return rows[i];
    return 0;
}

static inline void z72_stock_values_rows(z72_u32 (*rows)[7],z72_u32 count,
                                         const z72_u32 (*stock)[7],z72_u32 stock_count)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_menu_resources *r=z72_feature_registry[i]->resources;
        if (!r || !r->stock_value || !r->stock_control || !r->stock_slot) continue;
        z72_u32 *row=(z72_u32 *)z72_stock_value_row((const z72_u32 (*)[7])rows,count,r->stock_control);
        const z72_u32 *native=z72_stock_value_row(stock,stock_count,r->stock_control);
        if (!row || !native) continue;
        const char *text=r->stock_value();
        if (text && Z72_SWITCH_WORD(0xb20287b8u+12u*r->stock_slot)) {
            Z72_SWITCH_CALL(0x10636a07u,void,const char *,z72_u32,z72_u32)(text,r->stock_slot,2);
            row[4]=native[4]|8u; row[5]=r->stock_slot;
        } else {
            row[4]=native[4]; row[5]=native[5];
        }
    }
}

static inline void z72_stock_values_paint(const z72_u32 *page)
{
    const z72_u32 pool=page[9],header=page[10];
    if (!pool || !header) return;
    const z72_u32 (*rows)[7]=(const z72_u32 (*)[7])Z72_SWITCH_WORD(header+12);
    const z72_u32 count=Z72_SWITCH_WORD(header+20)&0xffffu;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_menu_resources *r=z72_feature_registry[i]->resources;
        if (!r || !r->stock_value || !r->stock_control || !r->stock_slot) continue;
        const z72_u32 row=Z72_SWITCH_CALL(0x10638957u,z72_u32,const z72_u32 *,z72_u32)(page,r->stock_control)&0xffffu;
        /* Only a row built for this slot has a dynamic text widget. */
        if (row>=count || rows[row][6]!=r->stock_control || !(rows[row][4]&8u) || rows[row][5]!=r->stock_slot) continue;
        if (!Z72_SWITCH_CALL(0x1063464fu,z72_u32,z72_u32,z72_u32,z72_u32)(pool,row,0)) continue;
        const z72_u32 widget=Z72_SWITCH_CALL(0x1063466du,z72_u32,z72_u32,z72_u32,z72_u32)(pool,row,0);
        if (widget) Z72_SWITCH_CALL(0x106361cdu,void,z72_u32,z72_u32)(widget,r->stock_slot);
    }
}
#endif
