/* SPDX-License-Identifier: MIT */

enum {
    OG_SIZE_HEADER=0xb185279cu, OG_SIZE_PAGE=0xb2bb9e64u,
    OG_SIZE_ROWS=15u, OG_SIZE_FHD25=10u, OG_SIZE_INSERT=OG_SIZE_FHD25+1u,
    OG_SIZE_EVENTS=18u, OG_STOCK_EVENTS=19u, OG_EVENT_END=0x31au,
    OG_SIZE_ITEM=0x2eb0u, OG_SIZE_FHD25_PICK=0x105941c3u
};

static struct {
    u32 rows[OG_SIZE_ROWS+1u][7], maps[OG_SIZE_ROWS+1u], events[OG_SIZE_EVENTS][4];
} og_size_menu;

static u32 og_size_preset(void)
{
    u32 (*const setting)(u32)=CALL(0x1063c7d5u,u32,u32);
    const u32 rate=(u8)setting(0xc02u), size=(u8)setting(0xc01u), slow=(u8)setting(0xc03u);
    return CALL(0x106308cdu,u32,u32,u32,u32)(rate,size,slow);
}

#include "open_gate_mode_icons.h"

static u32 og_stock_events[OG_SIZE_ROWS][OG_STOCK_EVENTS][4];

/* The native callbacks receive the UI event context, not the preset index. */
#define OG_STOCK_PICK(index) \
    static u32 og_size_stock_##index(u32 a,u32 b,u32 c,u32 d) \
    { \
        const u32 stage=load(&state); \
        if (load(&og_preference) && !og_save_choice(0)) return 1; \
        if (og_selected_stage(stage)) store(&og_stock_requested,1); \
        const u32 events=WORD(0x1178a43cu+4u*index); \
        return CALL(WORD(events+6u*16u+4u),u32,u32,u32,u32,u32)(a,b,c,d); \
    }
OG_STOCK_PICK(0)
OG_STOCK_PICK(1)
OG_STOCK_PICK(2)
OG_STOCK_PICK(3)
OG_STOCK_PICK(4)
OG_STOCK_PICK(5)
OG_STOCK_PICK(6)
OG_STOCK_PICK(7)
OG_STOCK_PICK(8)
OG_STOCK_PICK(9)
OG_STOCK_PICK(10)
OG_STOCK_PICK(11)
OG_STOCK_PICK(12)
OG_STOCK_PICK(13)
OG_STOCK_PICK(14)
#undef OG_STOCK_PICK

static const u32 og_stock_pickers[OG_SIZE_ROWS]={
    (u32)og_size_stock_0,(u32)og_size_stock_1,(u32)og_size_stock_2,(u32)og_size_stock_3,
    (u32)og_size_stock_4,(u32)og_size_stock_5,(u32)og_size_stock_6,(u32)og_size_stock_7,
    (u32)og_size_stock_8,(u32)og_size_stock_9,(u32)og_size_stock_10,(u32)og_size_stock_11,
    (u32)og_size_stock_12,(u32)og_size_stock_13,(u32)og_size_stock_14
};

static u32 og_size_pick(u32 a,u32 b,u32 c,u32 d)
{
    if (og_mode_selected()) return !og_confirm_choice();
    if (og_engaged() || !og_fx_selected() || BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE) ||
        !z72_movie_mode_available(Z72_MOVIE_OPEN_GATE)) return 1;
    if (og_size_preset()!=OG_SIZE_FHD25) {
        CALL(OG_SIZE_FHD25_PICK,u32,u32,u32,u32,u32)(a,b,c,d);
        if (og_size_preset()!=OG_SIZE_FHD25) return 1;
    }
    store(&og_i_requested,0u);
    return arm_expand() && og_confirm_choice() ? 0u : 1u;
}

static int og_size_prepare(void)
{
    const u32 (*rows)[7]=(const u32 (*)[7])0x11767358u;
    const u32 *maps=(const u32 *)0x1178a43cu;
    const u32 *events=(const u32 *)0x1176d96cu;
    if (WORD(OG_SIZE_PAGE)!=0x1020002u || WORD(OG_SIZE_PAGE+0x28u)!=OG_SIZE_HEADER ||
        WORD(OG_SIZE_HEADER+4u)!=0x1187c570u || WORD(OG_SIZE_HEADER+12u)!=(u32)rows ||
        WORD(OG_SIZE_HEADER+16u)!=(u32)maps || WORD(OG_SIZE_HEADER+20u)!=0x8000fu ||
        rows[OG_SIZE_FHD25][0]!=0x6e8u || rows[OG_SIZE_FHD25][6]!=0x196bu ||
        maps[OG_SIZE_FHD25]!=(u32)events || events[6u*4u+1u]!=OG_SIZE_FHD25_PICK ||
        events[(OG_SIZE_EVENTS-1u)*4u]!=OG_EVENT_END) return 0;

    if (!og_icons_prepare()) return 0;
    for (u32 i=0;i<OG_SIZE_ROWS;++i) {
        const u32 to=i+(i>=OG_SIZE_INSERT);
        CALL(0x10360facu,void,void *,const void *,u32)(og_size_menu.rows[to],rows[i],sizeof(rows[i]));
        const u32 (*native)[4]=(const u32 (*)[4])maps[i];
        if (native[6][0]!=0x257u) return 0;
        u32 j=0;
        for (;j<OG_STOCK_EVENTS;++j) {
            for (u32 k=0;k<4;++k) og_stock_events[i][j][k]=native[j][k];
            if (native[j][1]==native[6][1]) og_stock_events[i][j][1]=og_stock_pickers[i];
            if (native[j][0]==OG_EVENT_END) break;
        }
        if (j==OG_STOCK_EVENTS) return 0;
        og_size_menu.maps[to]=(u32)og_stock_events[i];
    }
    u32 *item=og_size_menu.rows[OG_SIZE_INSERT];
    CALL(0x10360facu,void,void *,const void *,u32)(item,rows[OG_SIZE_FHD25],sizeof(rows[0]));
    item[0]=og_size_title; /* Keep the stock row style for a language-table label. */
    item[5]=OG_ICON_MENU;
    item[6]=OG_SIZE_ITEM;
    CALL(0x10360facu,void,void *,const void *,u32)(og_size_menu.events,events,sizeof(og_size_menu.events));
    for (u32 i=0;i<OG_SIZE_EVENTS;++i) {
        u32 *event=og_size_menu.events[i];
        if (event[0]==0x257u || event[0]==0x25cu || event[0]==0x27du) event[1]=(u32)og_size_pick;
    }
    og_size_menu.maps[OG_SIZE_INSERT]=(u32)og_size_menu.events;
    return 1;
}

static void og_size_publish(void)
{
    z72_inline_call_install(&og_i_redraw_site,(u32)og_i_page_redraw_hook);
    WORD(OG_SIZE_HEADER+12u)=(u32)og_size_menu.rows;
    WORD(OG_SIZE_HEADER+16u)=(u32)og_size_menu.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    WORD(OG_SIZE_HEADER+20u)=0x80010u;
    og_icons_install();
}
