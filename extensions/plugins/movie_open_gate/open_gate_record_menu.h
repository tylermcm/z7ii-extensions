/* SPDX-License-Identifier: MIT */

enum {
    OG_SIZE_HEADER=0xb185279cu, OG_SIZE_PAGE=0xb2bb9e64u,
    OG_SIZE_ROWS=15u, OG_SIZE_TOTAL=OG_SIZE_ROWS+OG_CHOICES,
    OG_SIZE_EVENTS=18u, OG_STOCK_EVENTS=19u, OG_EVENT_END=0x31au,
    OG_SIZE_ITEM=0x2eb0u
};

static struct {
    u32 rows[OG_SIZE_TOTAL][7], maps[OG_SIZE_TOTAL], events[OG_CHOICES][OG_SIZE_EVENTS][4];
} og_size_menu;

static u32 og_size_preset(void)
{
    u32 (*const setting)(u32)=CALL(0x1063c7d5u,u32,u32);
    const u32 rate=(u8)setting(0xc02u), size=(u8)setting(0xc01u), slow=(u8)setting(0xc03u);
    return CALL(0x106308cdu,u32,u32,u32,u32)(rate,size,slow);
}

static u32 og_size_pick(u32 choice,u32 a,u32 b,u32 c,u32 d);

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

static u32 og_size_pick(u32 choice,u32 a,u32 b,u32 c,u32 d)
{
    const u32 stage=load(&state), preset=og_rates[choice].preset;
    if (og_mode_selected() && load(&og_active_choice)==choice) return !og_confirm_choice(choice);
    if (!og_fx_selected() || BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE) ||
        (stage==IDLE && !z72_movie_mode_available(Z72_MOVIE_OPEN_GATE))) return 1;
    if (stage!=IDLE && stage!=PRIME && stage!=WIDE && stage!=SUSPENDED) return 1;
    const u32 previous=load(&og_stock_requested);
    if (stage!=IDLE) store(&og_stock_requested,1u);
    if (og_size_preset()!=preset) {
        const u32 pick=og_rates[choice].pick;
        CALL(pick,u32,u32,u32,u32,u32)(a,b,c,d);
        if (og_size_preset()!=preset) {
            if (load(&state)==stage) store(&og_stock_requested,previous);
            return 1;
        }
    }
    /* Let the stock transition finish before the new rate claims the pipeline. */
    u32 expected=PRIME;
    __atomic_compare_exchange_n(&state,&expected,DECLINED,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
    if (!og_save_choice(choice)) return 1;
    store(&og_menu_pending,choice);
    return 0;
}

static u32 og_size_pick25(u32 a,u32 b,u32 c,u32 d)
{
    return og_size_pick(OG_25,a,b,c,d);
}

static u32 og_size_pick30(u32 a,u32 b,u32 c,u32 d)
{
    return og_size_pick(OG_30,a,b,c,d);
}

static u32 og_size_pick50(u32 a,u32 b,u32 c,u32 d)
{
    return og_size_pick(OG_50,a,b,c,d);
}

static int og_size_prepare(void)
{
    const u32 (*rows)[7]=(const u32 (*)[7])0x11767358u;
    const u32 *maps=(const u32 *)0x1178a43cu;
    if (WORD(OG_SIZE_PAGE)!=0x1020002u || WORD(OG_SIZE_PAGE+0x28u)!=OG_SIZE_HEADER ||
        WORD(OG_SIZE_HEADER+4u)!=0x1187c570u || WORD(OG_SIZE_HEADER+12u)!=(u32)rows ||
        WORD(OG_SIZE_HEADER+16u)!=(u32)maps || WORD(OG_SIZE_HEADER+20u)!=0x8000fu) return 0;

    if (!og_icons_prepare()) return 0;
    void (*const copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    for (u32 i=0;i<OG_SIZE_ROWS;++i) {
        copy(og_size_menu.rows[i],rows[i],sizeof(rows[i]));
        const u32 (*native)[4]=(const u32 (*)[4])maps[i];
        if (native[6][0]!=0x257u) return 0;
        u32 j=0;
        for (;j<OG_STOCK_EVENTS;++j) {
            for (u32 k=0;k<4;++k) og_stock_events[i][j][k]=native[j][k];
            if (native[j][1]==native[6][1]) og_stock_events[i][j][1]=og_stock_pickers[i];
            if (native[j][0]==OG_EVENT_END) break;
        }
        if (j==OG_STOCK_EVENTS) return 0;
        og_size_menu.maps[i]=(u32)og_stock_events[i];
    }

    static const u32 pickers[]={0,(u32)og_size_pick25,(u32)og_size_pick30,(u32)og_size_pick50};
    for (u32 choice=OG_25;choice<=OG_CHOICES;++choice) {
        const struct og_rate *rate=&og_rates[choice];
        const u32 i=rate->preset;
        const u32 to=OG_SIZE_ROWS+choice-1u;
        const u32 (*native)[4]=(const u32 (*)[4])maps[i];
        if (rows[i][0]!=0x6deu+i || rows[i][6]!=0x1961u+i ||
            maps[i]!=0x1176d96cu-(OG_SIZE_FHD25-i)*0x120u ||
            native[6][1]!=rate->pick ||
            native[OG_SIZE_EVENTS-1u][0]!=OG_EVENT_END) return 0;
        u32 *item=og_size_menu.rows[to];
        copy(item,rows[i],sizeof(rows[i]));
        item[0]=og_size_title+(choice==OG_25 ? 0u : choice);
        item[5]=og_menu_icon(choice);
        item[6]=OG_SIZE_ITEM+choice-1u;
        u32 (*events)[4]=og_size_menu.events[choice-1u];
        copy(events,native,sizeof(og_size_menu.events[0]));
        for (u32 j=0;j<OG_SIZE_EVENTS;++j) {
            if (events[j][0]==0x257u || events[j][0]==0x25cu || events[j][0]==0x27du)
                events[j][1]=pickers[choice];
        }
        og_size_menu.maps[to]=(u32)events;
    }
    return 1;
}

static void og_size_publish(void)
{
    z72_inline_call_install(&og_i_redraw_site,(u32)og_i_page_redraw_hook);
    WORD(OG_SIZE_HEADER+12u)=(u32)og_size_menu.rows;
    WORD(OG_SIZE_HEADER+16u)=(u32)og_size_menu.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    WORD(OG_SIZE_HEADER+20u)=0x80000u|OG_SIZE_TOTAL;
    og_icons_install();
}
