/* SPDX-License-Identifier: MIT */
#include "highlights.h"
#include "setup_switch.h"
#include "photo_menu.h"
typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
static z72_open_setup_choice open_choice;

static struct {
    u32 header[6],title[32],rows[8][7],maps[8],events[8][ROTATION_EVENTS][4];
} zebra_views[3];
static u32 zebra_callbacks[5],zebra_view,zebra_root_row;

static u32 zebra_pattern_value(u32 pattern)
{
    return pattern==1 ? 0x695u : pattern==2 ? 0x696u : 0x697u;
}
static u32 zebra_threshold_value(u32 threshold)
{
    static const u32 labels[]={0x686,0x687,0x688,0x69e,0x689,0x68a,0x68b,0x68c};
    return labels[threshold<8 ? threshold : 1];
}
static void zebra_menu_values(void)
{
    static const char *const thresholds[]={"255","248","235","224","213","202","191","180"};
    u32 value=zebra_settings(),pattern=value&3u;
    zebra_views[0].rows[0][5]=pattern==1 ? 0xbb4u : pattern==2 ? 0xfbeu : 0xd1u;
    zebra_views[0].rows[1][5]=Z72_MENU_SLOT+5;
    CALL(0x10636a07u,void,const char *,u32,u32)(thresholds[value>>2],Z72_MENU_SLOT+5,2);
}

static void zebra_page_init(const u32 *page)
{
    u32 row=zebra_root_row;
    u32 pattern=zebra_settings()&3u;
    if (zebra_view==1) row=pattern ? pattern-1 : 2;
    if (zebra_view==2) row=(zebra_settings()>>2);
    u32 id=0x2f80u+zebra_view*16+row;
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static u32 zebra_show(u32 view)
{
    if (view>2) return 1;
    u32 old=zebra_view;
    zebra_menu_values();
    zebra_view=view;
    u32 result=z72_setup_menu_show_child(zebra_views[old].header,zebra_views[view].header,zebra_callbacks);
    if (result) zebra_view=old;
    return result;
}

static u32 zebra_back(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; return zebra_show(0); }
static u32 open_zebra_pattern(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; zebra_root_row=0; return zebra_show(1); }
static u32 open_zebra_threshold(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; zebra_root_row=1; return zebra_show(2); }
static u32 open_zebra_menu(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    zebra_root_row=zebra_view=0;
    zebra_menu_values();
    return open_choice(zebra_views[0].header,zebra_callbacks);
}

static u32 zebra_pick(u32 row)
{
    if (!zebra_view || row>=(zebra_view==1 ? 3u : 8u)) return 1;
    u32 value=zebra_settings();
    u32 pattern=zebra_view==1 ? (row<2 ? row+1 : 0) : value&3u;
    u32 threshold=zebra_view==2 ? row : value>>2;
    if (!zebra_save(pattern,threshold)) return 1;
    z72_photo_menu_refresh_status(&zebra_setup);
    return zebra_show(0);
}
#define Z72_CHOICE_PICK(n) \
static u32 choice_pick_##n(u32 a,u32 b,u32 c,u32 d) \
{ (void)a; (void)b; (void)c; (void)d; return zebra_pick(n); }
Z72_CHOICE_PICK(0)
Z72_CHOICE_PICK(1)
Z72_CHOICE_PICK(2)
Z72_CHOICE_PICK(3)
Z72_CHOICE_PICK(4)
Z72_CHOICE_PICK(5)
Z72_CHOICE_PICK(6)
Z72_CHOICE_PICK(7)
#undef Z72_CHOICE_PICK

static struct z72_menu_page bind_page(u32 first,z72_open_setup_choice opener)
{
    static const u32 counts[]={2,3,8},headers[]={0xb18512b4,0xb18512cc,0xb18512e4};
    open_choice=opener;
    const z72_menu_callback picks[]={choice_pick_0,choice_pick_1,choice_pick_2,choice_pick_3,
                                   choice_pick_4,choice_pick_5,choice_pick_6,choice_pick_7};
    const z72_menu_callback root[]={open_zebra_pattern,open_zebra_threshold};
    const u32 *events=(const u32 *)WORD(0x118111bcu);
    for (u32 view=0;view<3;++view) {
        u32 *header=zebra_views[view].header;
        const u32 *stock=(const u32 *)headers[view];
        const u32 *stock_title=(const u32 *)stock[2],*stock_rows=(const u32 *)stock[3];
        for (u32 i=0;i<6;++i) header[i]=stock[i];
        for (u32 i=0;i<(view ? 32u : 24u);++i) zebra_views[view].title[i]=stock_title[i];
        /* The native G7 graphic is a separate record before the Back button.
         * Remove it and terminate the shortened list; use the full title width. */
        u32 number=view ? 16u : 8u;
        for (u32 i=0;i<8;++i) {
            zebra_views[view].title[number+i]=stock_title[number+8+i];
            zebra_views[view].title[number+8+i]=0;
        }
        for (u32 i=0;i<8;++i) zebra_views[view].title[i]=((const u32 *)0x117ccfe8u)[i];
        zebra_views[view].title[0]=first;
        zebra_views[view].title[1]=1;
        if (view) {
            zebra_views[view].title[8]=first+view;
            zebra_views[view].title[9]=1;
        }
        header[2]=(u32)zebra_views[view].title;
        header[3]=(u32)zebra_views[view].rows; header[4]=(u32)zebra_views[view].maps;
        for (u32 row=0;row<counts[view];++row) {
            u32 *item=zebra_views[view].rows[row];
            for (u32 i=0;i<7;++i) item[i]=stock_rows[row*7+i];
            item[0]=view==1 ? zebra_pattern_value(row<2 ? row+1 : 0) :
                    view==2 ? zebra_threshold_value(row) :
                    first+1+row;
            item[6]=0x2f80u+view*16+row;
            for (u32 i=0;i<ROTATION_EVENTS;++i) {
                u32 *entry=zebra_views[view].events[row][i];
                for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
                u32 event=entry[0];
                if (event==0x257 || event==0x25c || event==0x27d || event==0x252) {
                    entry[1]=(u32)(view ? picks[row] : root[row]); entry[2]=0; entry[3]=0x430;
                }
                if (event==0x256 || event==0x271 || event==0x2cf || event==0x27f) {
                    entry[1]=view ? (u32)zebra_back : 0; entry[2]=0;
                    entry[3]=view ? 0x430 : 0x431;
                }
            }
            zebra_views[view].maps[row]=(u32)zebra_views[view].events[row];
        }
    }
    for (u32 i=0;i<5;++i) zebra_callbacks[i]=((const u32 *)0x10969c14u)[i];
    zebra_callbacks[0]=(u32)zebra_page_init;
    return (struct z72_menu_page){zebra_views[0].header,zebra_callbacks};
}

int zebra_menu_ready(void)
{
    return WORD(0xb18512b4u+20)==0x20002u && WORD(0xb18512ccu+20)==0x30003u &&
           WORD(0xb18512e4u+20)==0x70008u;
}

static u32 status(void) { return (zebra_settings()&3u) ? 0xd2u : 0xd1u; }
static u32 changed(void) { return zebra_settings()!=ZEBRA_DEFAULT; }
static const unsigned short *label(u32 lang,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Photo shooting highlights",u"Display pattern",u"Highlight threshold"},
        {u"照片拍摄加亮显示",u"显示图案",u"加亮阈值"},
        {u"照片拍攝加亮顯示",u"顯示圖案",u"加亮閾值"}
    };
    return labels[lang][offset];
}

const struct z72_feature_setup zebra_setup={
    .group=Z72_PHOTO_GROUP,.label_count=3,.label=label,
    .open=open_zebra_menu,.value=status,.bind_page=bind_page,.changed=changed,
    .help_text={
        u"Show a pattern over bright areas\nin photo live view. Choose the\npattern and brightness threshold.",
        u"在照片取景时用图案标出高亮区域。\n可选择图案和亮度阈值。",
        u"在相片取景時用圖案標出高亮區域。\n可選擇圖案和亮度閾值。",
    }
};
