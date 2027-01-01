/* SPDX-License-Identifier: MIT */
#include "wifi_settings.h"
#include "setup_switch.h"
#include "menu_font.h"
#include "menu_region_glyphs.h"
#include "wireless.h"

#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL Z72_SWITCH_CALL

enum { ROOT, REGION, WIDTH, PAGES };
enum { TITLE, REGION_TEXT, WIDTH_TEXT, MAINLAND, US, BODY, UNAVAILABLE, LABEL_COUNT };
enum { ROOT_ID=0x2fd8u, REGION_ID=0x2fd0u, WIDTH_ID=0x2fd4u, REGION_SLOT=279u };
static struct {
    u32 header[6],title[24],rows[Z72_WIFI_REGION_COUNT][7],maps[Z72_WIFI_REGION_COUNT];
    u32 events[Z72_WIFI_REGION_COUNT][ROTATION_EVENTS][4],callbacks[5];
} lists[WIDTH];
static struct setup_switch_menu width;
static struct z72_menu_page pages[PAGES];
static u32 first_label,view,root_row;
static z72_open_setup_choice open_page;

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Wi-Fi settings",u"Wi-Fi region",u"Enable 80 MHz WiFi",
         u"Mainland China",u"United States",u"Follow camera",u"Wi-Fi unavailable"},
        {u"Wi-Fi 设置",u"Wi-Fi 地区",u"开启 80 MHz WiFi",
         u"中国大陆",u"美国",u"跟随机身",u"Wi-Fi 不可用"},
        {u"Wi-Fi 設定",u"Wi-Fi 地區",u"開啟 80 MHz WiFi",
         u"中國大陸",u"美國",u"跟隨機身",u"Wi-Fi 無法使用"}
    };
    return labels[language][offset];
}

static void refresh_root(void)
{
    static const char *const codes[]={"CN","US"};
    u32 options=wifi_settings_options(),region=options&Z72_WIFI_REGION_MASK;
    u32 *item=lists[ROOT].rows[0];
    const int available=z72_wireless_available();
    lists[ROOT].title[0]=first_label+(available ? TITLE : UNAVAILABLE);
    item[4]=0x1001u;
    item[5]=0xd7u;
    if (region<Z72_WIFI_REGION_BODY && WORD(0xb20287b8u+12*REGION_SLOT)) {
        CALL(0x10636a07u,void,const char *,u32,u32)(codes[region],REGION_SLOT,2);
        item[4]=0x1009u;
        item[5]=REGION_SLOT;
    }
    lists[ROOT].rows[1][5]=options&Z72_WIFI_80MHZ_ON ? 0xd2u : 0xd1u;
}

static u32 show(u32 next)
{
    u32 previous=view;
    if (next==ROOT) refresh_root();
    view=next;
    u32 result=z72_setup_menu_show_child(pages[previous].header,pages[next].header,pages[next].callbacks);
    if (result) view=previous;
    return result;
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    view=ROOT;
    root_row=0;
    refresh_root();
    return open_page(pages[ROOT].header,pages[ROOT].callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return show(ROOT);
}

static void list_init(const u32 *page)
{
    u32 id=view==ROOT ? ROOT_ID+root_row : REGION_ID+(wifi_settings_options()&Z72_WIFI_REGION_MASK);
    if (CALL(0x1063bf77u,u32,void)()!=1) CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void width_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+WIDTH_TEXT,
                           WIDTH_ID+!(wifi_settings_options()&Z72_WIFI_80MHZ_ON));
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    if (CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE || view>=WIDTH ||
        WORD(ROTATION_PAGE+0x28)!=(u32)pages[view].header) return 1;
    u32 row=HALF(ROTATION_PAGE+0x16)+HALF(ROTATION_PAGE+0x18);
    if (view==ROOT && row<2) {
        root_row=row;
        return show(row ? WIDTH : REGION);
    }
    if (view!=REGION || row>=Z72_WIFI_REGION_COUNT ||
        !wifi_settings_save((wifi_settings_options()&~Z72_WIFI_REGION_MASK)|row)) return 1;
    return show(ROOT);
}

static u32 choose_width(int enabled)
{
    if (view!=WIDTH || WORD(ROTATION_PAGE+0x28)!=(u32)width.header) return 1;
    u32 next=(wifi_settings_options()&~Z72_WIFI_80MHZ_ON)|(enabled ? Z72_WIFI_80MHZ_ON : 0);
    if (!wifi_settings_save(next)) return 1;
    return show(ROOT);
}

static u32 enable_width(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d;return choose_width(1); }
static u32 disable_width(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d;return choose_width(0); }

static void prepare_list(u32 page,u32 count)
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU,*choice=(const u32 *)0xb18545fcu;
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    u32 *header=lists[page].header,*title=lists[page].title;
    for (u32 i=0;i<6;++i) header[i]=stock[i];
    for (u32 i=0;i<24;++i) title[i]=WORD(choice[2]+4*i);
    title[0]=first_label+(page==ROOT ? TITLE : REGION_TEXT);
    title[1]=1;
    header[2]=(u32)title;
    header[3]=(u32)lists[page].rows;
    header[4]=(u32)lists[page].maps;
    header[5]=(count<<16)|count;
    for (u32 row=0;row<count;++row) {
        u32 *item=lists[page].rows[row];
        for (u32 i=0;i<7;++i) item[i]=WORD(stock[3]+4*i);
        item[0]=first_label+(page==ROOT ? REGION_TEXT : MAINLAND)+row;
        item[1]=item[2]=0xffff;
        item[4]=page==ROOT ? 0x1001u : 0x1000u;
        item[5]=page==ROOT ? 0xd7u : 0xffffu;
        item[6]=(page==ROOT ? ROOT_ID : REGION_ID)+row;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=lists[page].events[row][i];
            for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
            u32 code=entry[0];
            if (code==0x257 || code==0x25c || code==0x27d || code==0x252) {
                entry[1]=(u32)pick; entry[2]=0; entry[3]=0x430;
            } else if (page==REGION && (code==0x256 || code==0x271 || code==0x2cf || code==0x27f)) {
                entry[1]=(u32)back; entry[2]=0; entry[3]=0x430;
            }
        }
        lists[page].maps[row]=(u32)lists[page].events[row];
    }
    for (u32 i=1;i<5;++i) lists[page].callbacks[i]=WORD(0x10969c14u+4*i);
    lists[page].callbacks[0]=(u32)list_init;
    pages[page]=(struct z72_menu_page){header,lists[page].callbacks};
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    first_label=text;
    open_page=opener;
    prepare_list(ROOT,2);
    prepare_list(REGION,Z72_WIFI_REGION_COUNT);
    const z72_menu_callback actions[]={enable_width,disable_width};
    setup_switch_prepare(&width,WIDTH_ID,actions,width_init);
    width.title[0]=first_label+WIDTH_TEXT;
    width.title[1]=1;
    for (u32 row=0;row<2;++row)
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=width.events[row][i];
            u32 code=entry[0];
            if (code==0x256 || code==0x271 || code==0x2cf || code==0x27f) {
                entry[1]=(u32)back; entry[2]=0; entry[3]=0x430;
            }
        }
    pages[WIDTH]=(struct z72_menu_page){width.header,width.callbacks};
    return pages[ROOT];
}

static u32 value(void) { return 0xd7u; }

/* Reuse the original region outlines with C 1.70 glyphs for the rest of
 * these three labels. The default Traditional Chinese face misses some. */
static const struct z72_menu_glyph region_glyphs[]={
    {0x0000,207,0x109e2fe2u+0x10a52u},
    {0x4e2d,122,0x109e2fe2u+0x481a6u},
    {0x56fd,175,0x109e2fe2u+0x2260cu},
    {0x570b,sizeof(region_u570b),(u32)region_u570b},
    {0x5927,177,0x109e2fe2u+0x1ad8eu},
    {0x673a,249,0x109e2fe2u+0x24ec8u},
    {0x6a5f,675,0x10972c2cu+0x50079u},
    {0x7f8e,sizeof(region_u7f8e),(u32)region_u7f8e},
    {0x8ddf,335,0x109e2fe2u+0x213cbu},
    {0x8eab,240,0x109e2fe2u+0x35e4au},
    {0x9646,sizeof(region_u9646),(u32)region_u9646},
    {0x9678,sizeof(region_u9678),(u32)region_u9678},
    {0x968f,428,0x109e2fe2u+0x39416u},
    {0x96a8,521,0x10972c2cu+0x51fa2u}
};
static const unsigned short region_labels[]={MAINLAND,US,BODY};
static const struct z72_menu_font region_font={
    region_glyphs,sizeof(region_glyphs)/sizeof(*region_glyphs),
    region_labels,sizeof(region_labels)/sizeof(*region_labels)
};

const struct z72_feature_setup wifi_settings_menu={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,.open=open,.value=value,.bind_page=bind_page,
    .menu_font=&region_font,
    .help_text={
        u"Set the Wi-Fi region and whether\nto enable 80 MHz Wi-Fi.",
        u"设置 Wi-Fi 地区和是否启用\n80 MHz Wi-Fi。",
        u"設定 Wi-Fi 地區和是否啟用\n80 MHz Wi-Fi。",
    }
};
