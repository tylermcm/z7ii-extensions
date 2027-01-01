/* SPDX-License-Identifier: MIT */
#include "dev_pair.h"
#include "card_memory.h"
#include "inline_call.h"
#define Z72_MENU_SLOT 259u
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define NATIVE Z72_SWITCH_CALL

enum {
    DEVELOPER_PAGE_ID=0x440, DEVELOPER_ROW_ID=0x37fcu,
    STOCK_ROWS=0x117d2e48u, STOCK_MAPS=0x11810d08u, STOCK_EVENTS=0x1180b848u,
    STOCK_SETUP_COUNT=0x8002au, NATIVE_PAGE_TABLE=0xb201bd08u,
    DYNAMIC_UTF16_TEXT=3, ROW_DYNAMIC_UTF16=0x2000u,
    STOCK_TEXT=1, FIRMWARE_VERSION_LABEL=0x3ff, WIDGET_WORDS=28,
    SIMPLIFIED_CHINESE=8, TRADITIONAL_CHINESE=9,
    FORMAT_TEXT=8, FORMAT_BYTES=9, FORMAT_BYTES_COPY=10, FORMAT_LANGUAGE=13
};
static const struct z72_inline_site page_lookup={
    .site=0x1061daaeu,.original=0x46022807u,.continuation=0x0000f04fu,.island=0x100ffa00u
};
static const struct z72_inline_site text_format={
    .site=0x1073a27au,.original=0x41f0e92du,.continuation=0x4605b08cu,.island=0x100ffa08u
};
static const unsigned short english[]=u"Developer mode";
static const unsigned short simplified[]=u"开发者模式",traditional[]=u"開發者模式";
static struct setup_switch_menu choice;
static u32 page[ROTATION_PAGE_WORDS];
static u32 stock_rows[Z72_MENU_ROWS+1][7],stock_maps[Z72_MENU_ROWS+1];
static u32 row_events[Z72_MENU_EVENTS][4],parent_row,*status_cell;

static u32 *resolve_page(u32 kind,u32 id)
{
    if (kind==2 && id==DEVELOPER_PAGE_ID) return page;
    /* Native lookup uses a separate array of 11-word pages for each kind. */
    return kind<7 ? (u32 *)(WORD(NATIVE_PAGE_TABLE+4u*kind)+ROTATION_PAGE_WORDS*4u*id) : 0;
}

__attribute__((naked)) static u32 native_text_format(const u32 *widget,unsigned char *format)
{
    __asm__ volatile("push.w {r4-r8,lr}\n ldr.w pc,1f\n .balign 4\n1: .word 0x1073a27f");
}

static u32 format_text(const u32 *widget,unsigned char *format)
{
    if (widget[2]!=Z72_MENU_SLOT || widget[3]!=DYNAMIC_UTF16_TEXT)
        return native_text_format(widget,format);
    /* Format the row and its submenu title like the stock Firmware version
     * label, then replace the text. The camera supplies the current language
     * and its matching face, size and spacing, so no restart is needed. */
    u32 stock[WIDGET_WORDS];
    for (u32 i=0;i<WIDGET_WORDS;++i) stock[i]=((const volatile u32 *)widget)[i];
    stock[2]=FIRMWARE_VERSION_LABEL;
    stock[3]=STOCK_TEXT;
    const u32 result=native_text_format(stock,format);
    u32 *words=(u32 *)format;
    const unsigned short *text=english;
    u32 bytes=sizeof(english)-sizeof(*english);
    if (words[FORMAT_LANGUAGE]==SIMPLIFIED_CHINESE) {
        text=simplified;
        bytes=sizeof(simplified)-sizeof(*simplified);
    } else if (words[FORMAT_LANGUAGE]==TRADITIONAL_CHINESE) {
        text=traditional;
        bytes=sizeof(traditional)-sizeof(*traditional);
    }
    words[FORMAT_TEXT]=(u32)text;
    words[FORMAT_BYTES]=words[FORMAT_BYTES_COPY]=bytes;
    return result;
}

static void init_page(const u32 *active)
{
    setup_switch_page_init_text(active,Z72_MENU_SLOT,DYNAMIC_UTF16_TEXT,
                                DEVELOPER_ROW_ID+!z72_dev_mode_enabled());
}

static u32 open_page(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if (page[9] || !NATIVE(0x1063a7a7u,u32,u32,u32)(2,DEVELOPER_PAGE_ID)) return 1;
    NATIVE(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    return 0;
}

static u32 save_mode(u32 value)
{
    if (!z72_dev_mode_save(value)) return 1;
    setup_switch_set_status(status_cell,parent_row,value);
    return 0;
}

static u32 enable(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save_mode(1);
}

static u32 disable(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save_mode(0);
}

void z72_dev_menu_install(const void *fallback_rows)
{
    volatile u32 *setup=(volatile u32 *)Z72_SETUP_MENU;
    u32 (*rows)[7]=(void *)setup[3];
    u32 *maps=(void *)setup[4];
    const u32 packed=setup[5],count=packed&0xffffu;
    const int stock=(u32)rows==STOCK_ROWS && (u32)maps==STOCK_MAPS && packed==STOCK_SETUP_COUNT;
    if (WORD(SETUP_PAGE)!=0x01ed0002u || WORD(SETUP_PAGE+0x28)!=Z72_SETUP_MENU ||
        (packed>>16)!=8 || count<Z72_MENU_ROWS || count>=Z72_MENU_ROWS+Z72_MENU_EXTRA_ROWS ||
        !WORD(0xb20287b4u+Z72_MENU_SLOT*12u+4u) ||
        WORD(STOCK_EVENTS+(Z72_MENU_EVENTS-1)*16u)!=0x31au) return;

    if (stock) {
        for (u32 i=0;i<count;++i) {
            for (u32 j=0;j<7;++j) stock_rows[i][j]=rows[i][j];
            stock_maps[i]=maps[i];
        }
        rows=stock_rows;
        maps=stock_maps;
    } else {
        /* The published SDK stores rows, maps and events contiguously.
         * Keep its rows in place so feature status updates still reach them. */
        if ((rows!=fallback_rows && ((u32)rows<Z72_PRIVATE_LOADER_BASE ||
             (u32)maps>=Z72_PRIVATE_LOADER_SCRATCH)) || (u32)maps<=(u32)rows) return;
        const u32 row_bytes=(u32)maps-(u32)rows;
        if (row_bytes%sizeof(*rows) || row_bytes<=count*sizeof(*rows) ||
            row_bytes>(Z72_MENU_ROWS+Z72_MENU_EXTRA_ROWS)*sizeof(*rows)) return;
        for (u32 i=0;i<count;++i)
            if ((rows[i][4]&(ROW_DYNAMIC_UTF16|0x200u)) && rows[i][0]==Z72_MENU_SLOT) return;
    }

    const z72_menu_callback actions[]={enable,disable};
    setup_switch_prepare(&choice,DEVELOPER_ROW_ID,actions,init_page);
    page[0]=(DEVELOPER_PAGE_ID<<16)|2u;
    page[1]=WORD(SETUP_PAGE+4);
    page[4]=(u32)choice.callbacks;
    page[10]=(u32)choice.header;
    if (z72_inline_entry_install(&text_format,(u32)format_text)!=Z72_INLINE_READY ||
        z72_inline_replace_install(&page_lookup,(u32)resolve_page)!=Z72_INLINE_READY) return;

    NATIVE(0x10636a6bu,void,const unsigned short *,u32,u32)(english,Z72_MENU_SLOT,0);
    z72_menu_prepare_row_data(rows[count],row_events,DEVELOPER_ROW_ID+2u,open_page,
                              z72_dev_mode_enabled() ? 0xd2u : 0xd1u);
    rows[count][0]=Z72_MENU_SLOT;
    rows[count][4]=0x1001u|ROW_DYNAMIC_UTF16;
    maps[count]=(u32)row_events;
    parent_row=count;
    status_cell=&rows[count][5];
    __asm__ volatile("dmb sy" ::: "memory");
    setup[3]=(u32)rows;
    setup[4]=(u32)maps;
    setup[5]=packed+1;
}
