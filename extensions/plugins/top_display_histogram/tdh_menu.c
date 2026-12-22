/* SPDX-License-Identifier: MIT */
/* Setup menu row "Top display histogram (test)": OFF / ON / ON - test pattern.
 * A native three-row Setup page (the layout screenshots uses); a pick saves
 * TDHIST.CFG and returns to the Setup menu. */
#include "tdh.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "features.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
enum { TITLE, ROW_OFF, ROW_ON, ROW_PATTERN, LABEL_COUNT };
enum { ROWS=3, FIRST_ROW=0x37c0u };

static u32 mode;
static z72_open_setup_choice open_setup;
static struct {
    u32 header[6],title[24],rows[ROWS][7],maps[ROWS];
    u32 events[ROWS][ROTATION_EVENTS+1][4],callbacks[5];
} page;

static int valid(u32 value) { return value<TDH_MODE_COUNT; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("TDHIST",0x31484454u,valid);

u32 tdh_mode(void) { return __atomic_load_n(&mode,__ATOMIC_ACQUIRE); }

void tdh_load_settings(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&mode,value>0 && valid((u32)value) ? (u32)value : TDH_OFF,__ATOMIC_RELEASE);
}

int tdh_save_mode(u32 value)
{
    if (!valid(value)) return 0;
    if (value==tdh_mode()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&mode,value,__ATOMIC_RELEASE);
    return 1;
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const texts[3][LABEL_COUNT]={
        {u"Top display histogram (test)",u"OFF",u"ON",u"ON - test pattern"},
        {u"顶部显示屏直方图 (测试)",u"关闭",u"开启",u"开启 - 测试图案"},
        {u"頂部顯示幕直方圖 (測試)",u"關閉",u"開啟",u"開啟 - 測試圖案"},
    };
    return texts[language][offset];
}

static u32 status(void) { return tdh_mode()==TDH_OFF ? 0xd1u : 0xd2u; }

static void init(const u32 *view)
{
    u32 id=FIRST_ROW+tdh_mode();
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(view,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(view,id,1);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return open_setup(page.header,page.callbacks);
}

static u32 pick(u32 value)
{
    if (WORD(ROTATION_PAGE+0x28)!=(u32)page.header) return 1;
    if (!tdh_save_mode(value)) return 1;
    z72_setup_menu_refresh_status(&tdh_menu);
    return 0;
}

static u32 pick_off(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return pick(TDH_OFF); }
static u32 pick_on(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return pick(TDH_ON); }
static u32 pick_pattern(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return pick(TDH_TEST_PATTERN); }

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu;
    const u32 *list=(const u32 *)Z72_SETUP_MENU;
    const u32 *events=(const u32 *)WORD(stock[4]);
    const z72_menu_callback actions[ROWS]={pick_off,pick_on,pick_pattern};
    void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    open_setup=opener;
    copy(page.header,stock,sizeof(page.header));
    copy(page.title,(const void *)stock[2],sizeof(page.title));
    copy(page.callbacks,(const void *)0x10969c14u,sizeof(page.callbacks));
    page.title[0]=text+TITLE;
    page.title[1]=1;
    page.header[0]=list[0];
    page.header[1]=0x1187c510u; /* Native three-row layout. */
    page.header[2]=(u32)page.title;
    page.header[3]=(u32)page.rows;
    page.header[4]=(u32)page.maps;
    page.header[5]=(ROWS<<16)|ROWS;
    page.callbacks[0]=(u32)init;
    for (u32 row=0;row<ROWS;++row) {
        u32 *item=page.rows[row];
        copy(item,(const void *)list[3],sizeof(page.rows[row]));
        item[0]=text+ROW_OFF+row;
        item[1]=item[2]=0xffffu;
        item[3]=0;
        item[4]=0x1000u;
        item[5]=0xffffu;
        item[6]=FIRST_ROW+row;
        page.maps[row]=(u32)page.events[row];
        copy(page.events[row],events,ROTATION_EVENTS*sizeof(page.events[row][0]));
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=page.events[row][i];
            if (entry[0]==0x257 || entry[0]==0x25c || entry[0]==0x27d) {
                entry[1]=(u32)actions[row];
                entry[2]=0;
                entry[3]=0x431u;
            } else if (entry[0]==0x252 || entry[0]==0x27f) {
                entry[1]=entry[2]=0;
                entry[3]=0x430u;
            }
        }
        z72_f2_add_right(page.events[row],ROTATION_EVENTS,(u32)actions[row],0x431u);
    }
    return (struct z72_menu_page){page.header,page.callbacks};
}

const struct z72_feature_setup tdh_menu={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,
    .open=open,.value=status,.bind_page=bind_page
};
