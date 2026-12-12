/* SPDX-License-Identifier: MIT */
#include "guides.h"
#include "menu_font.h"

typedef z72_u32 u32;
typedef u32 (*action)(u32,u32,u32,u32);
/* Rows beyond the visible count scroll, as in the composition opacity list. */
enum { LINE_ROWS=6, MAX_ROWS=13, VISIBLE=7, EVENTS=17, FIRST_ID=0x3720u, VALUE_SLOT=288u };
enum { LABEL_TWO, LABEL_THREE, LABEL_FOUR, LABEL_SIX, LABEL_GOLDEN,
       LABEL_SPIRAL_UL, LABEL_SPIRAL_UR, LABEL_SPIRAL_LL, LABEL_SPIRAL_LR,
       LABEL_TRIANGLES_DOWN, LABEL_TRIANGLES_UP, LABEL_DYNAMIC, LABEL_COUNT };
static volatile u32 *const header=(volatile u32 *)0xb18509fcu;
static volatile u32 *const page=(volatile u32 *)0xb2bbb56cu;
static const u32 (*const stock_rows)[7]=(const u32 (*)[7])0x116e16f4u;
static const u32 *const stock_maps=(const u32 *)0x1171e804u;
static const u32 *const stock_callbacks=(const u32 *)0x10968d64u;
/* Nikon's centered choice layouts for 6 and 7 rows: word 0 is the row count. */
static const u32 *layout(u32 visible)
{
    return (const u32 *)(visible==7 ? 0x1187c560u : 0x1187c550u);
}
static u32 visible_rows(u32 count) { return count<VISIBLE ? count : VISIBLE; }
struct grid_row { unsigned char style,label; };
static const struct grid_row table[MAX_ROWS]={
    {GRID_OFF,0xff},{GRID_TWO,LABEL_TWO},{GRID_THIRDS,LABEL_THREE},{GRID_FOUR,LABEL_FOUR},
    {GRID_SIX,LABEL_SIX},{GRID_GOLDEN,LABEL_GOLDEN},
    /* Module-drawn guides (rear monitor). Spiral bit 0 mirrors left-right,
     * bit 1 top-bottom; the unmirrored spiral converges lower right. */
    {GRID_SPIRAL+3,LABEL_SPIRAL_UL},{GRID_SPIRAL+2,LABEL_SPIRAL_UR},
    {GRID_SPIRAL+1,LABEL_SPIRAL_LL},{GRID_SPIRAL,LABEL_SPIRAL_LR},
    {GRID_TRIANGLES,LABEL_TRIANGLES_DOWN},{GRID_TRIANGLES+1,LABEL_TRIANGLES_UP},
    {GRID_DYNAMIC,LABEL_DYNAMIC}
};
static struct {
    u32 rows[MAX_ROWS][7],maps[MAX_ROWS],events[MAX_ROWS][EVENTS][4],callbacks[5];
} menu;
static u32 first_text,row_count;

static u32 pick_row(u32 row,u32 a,u32 b,u32 c,u32 d)
{
    u32 style=table[row].style;
    if (!grid_save(style)) return 1;
    /* Hardware grids keep Nikon's d12 switch on; Off and module-drawn guides
     * turn Nikon's line grid off. */
    action notify=(action)(grid_is_lines(style) && style!=GRID_OFF ? 0x106c7c5fu : 0x106c7c69u);
    return notify(a,b,c,d);
}

#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) { return pick_row(n,a,b,c,d); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6)
PICK(7) PICK(8) PICK(9) PICK(10) PICK(11) PICK(12)
#undef PICK
static const action actions[MAX_ROWS]={pick0,pick1,pick2,pick3,pick4,pick5,pick6,
                                       pick7,pick8,pick9,pick10,pick11,pick12};

static u32 init(u32 current,u32 b,u32 c,u32 d)
{
    (void)b; (void)c; (void)d;
    u32 row=0,style=grid_style();
    while (row<row_count && table[row].style!=style) ++row;
    const u32 id=FIRST_ID+(row<row_count ? row : 0);
    if (((u32 (*)(void))0x1063bf77u)()!=1)
        ((void (*)(u32,u32))0x10638983u)(current,id);
    return ((u32 (*)(u32,u32,u32))0x1063ac0du)(current,id,1);
}

int grid_menu_prepare(void)
{
    if (page[0]!=0x01880002u || page[4]!=(u32)stock_callbacks || page[10]!=(u32)header ||
        header[1]!=0x1187c500u || header[3]!=(u32)stock_rows || header[4]!=(u32)stock_maps ||
        header[5]!=0x20002u || stock_callbacks[0]!=0x106c17a9u) return 0;
    grid_guides_prepare();
    row_count=grid_guides_available() ? MAX_ROWS : LINE_ROWS;
    if (row_count<6 || *layout(visible_rows(row_count))!=visible_rows(row_count)) return 0;
    for (u32 r=0;r<2;++r)
        if (((const u32 *)stock_maps[r])[(EVENTS-1)*4]!=0x31au) return 0;
    for (u32 r=0;r<row_count;++r) {
        const u32 stock=r==0 ? 1u : 0u;
        const u32 *events=(const u32 *)stock_maps[stock];
        for (u32 k=0;k<7;++k) menu.rows[r][k]=stock_rows[stock][k];
        /* Off keeps its stock localized resource. The other labels use
         * permanent text IDs allocated by the shared menu service. */
        if (table[r].label!=0xff) menu.rows[r][0]=first_text+table[r].label;
        menu.rows[r][6]=FIRST_ID+r;
        for (u32 n=0;n<EVENTS;++n) {
            u32 *event=menu.events[r][n];
            for (u32 k=0;k<4;++k) event[k]=events[n*4+k];
            if (event[0]==0x257 || event[0]==0x27d) event[1]=(u32)actions[r];
        }
        menu.maps[r]=(u32)menu.events[r];
    }
    for (u32 k=0;k<5;++k) menu.callbacks[k]=stock_callbacks[k];
    menu.callbacks[0]=(u32)init;
    return 1;
}

void grid_menu_publish(void)
{
    page[4]=(u32)menu.callbacks;
    const u32 visible=visible_rows(row_count);
    header[1]=(u32)layout(visible);
    header[3]=(u32)menu.rows;
    header[4]=(u32)menu.maps;
    __asm__ volatile("dmb sy" ::: "memory");
    header[5]=(visible<<16)|row_count;
}

static void bind(u32 text,u32 icon) { (void)icon; first_text=text; }

/* Custom Settings d13 value. A guide keeps Nikon's line grid (d12 switch)
 * Off, so Nikon's own value would read OFF; show the guide instead. Off and
 * line grids keep Nikon's value. Three characters: in the value column's
 * dynamic text these measure 54-56 px, Nikon's OFF 56 px; four characters
 * fill the 80 px box edge to edge. Spiral corner, triangle diagonal. */
const char *grid_menu_value(void)
{
    static const char *const values[MAX_ROWS-LINE_ROWS]={"SUL","SUR","SLL","SLR","Tr\\","Tr/","Dyn"};
    const u32 style=grid_style();
    if (!grid_is_guide(style)) return 0;
    for (u32 r=LINE_ROWS;r<MAX_ROWS;++r)
        if (table[r].style==style) return values[r-LINE_ROWS];
    return 0;
}
static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const sizes[]={u"2x2",u"3x3",u"4x4",u"6x6"};
    static const unsigned short *const golden_ratio[]={u"Golden ratio",u"黄金分割",u"黃金分割"};
    /* English in every language until the Chinese glyphs are checked. */
    static const unsigned short *const guides[]={
        u"Golden spiral, upper left",u"Golden spiral, upper right",
        u"Golden spiral, lower left",u"Golden spiral, lower right",
        u"Golden triangles, descending",u"Golden triangles, ascending",u"Dynamic symmetry"};
    if (offset>LABEL_GOLDEN) return guides[offset-LABEL_SPIRAL_UL];
    return offset<LABEL_GOLDEN ? sizes[offset] : golden_ratio[language<3 ? language : 0];
}

/* Outlines borrowed from the C 1.70 faces, including 割 in the Japanese face. */
static const struct z72_menu_glyph glyphs[]={
    {0,207,0x109f3a34u},
    {0x5206,252,0x109e2fe2u+0x1ee35u}, {0x5272,277,0x10b664adu+0x188d2u},
    {0x91d1,303,0x10972c2cu+0x26691u}, {0x9ec3,349,0x10972c2cu+0x3ef35u},
    {0x9ec4,312,0x109e2fe2u+0x2444au}
};
static const unsigned short font_labels[]={LABEL_GOLDEN};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,1};
/* Nikon's Framing grid display control (stock d12, shown as d13). */
const struct z72_menu_resources grid_resources={.labels=LABEL_COUNT,.label=label,.bind=bind,.menu_font=&font,
                                                .stock_control=0x1c12u,.stock_slot=VALUE_SLOT,
                                                .stock_value=grid_menu_value};
