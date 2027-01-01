/* SPDX-License-Identifier: MIT */
#include "flexible.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "setup_switch.h"
#include "../live_lut/lut_peer.h"

enum { TITLE, PREVIEW, BASE, STRENGTH, NEUTRAL, PERCENT_0, SHORT_BASE=PERCENT_0+LUT_STRENGTH_MAX+1 };
enum { PREVIEW_ROW, BASE_ROW, STRENGTH_ROW, ROOT_ROWS };
enum {
    ROOT_ID=0x3682u, PREVIEW_ID=0x3680u, BASE_ID=0x36a0u, STRENGTH_ID=0x36c0u,
    BASE_CHOICES=CLOUD_PC_NATIVE_COUNT+1, PC_ROWS=0x11822ae8u, PC_CREATIVE_START=8,
    VALUE_DASHES=0xd7u, HIDE_NATIVE_SCROLLBAR=0x8000u
};

static struct {
    u32 header[6],title[24],rows[ROOT_ROWS][7],maps[ROOT_ROWS],layout[4],callbacks[5];
    u32 events[ROOT_ROWS][ROTATION_EVENTS+1][4];
} root;
struct lut_choice_page {
    u32 header[6],title[24],rows[BASE_CHOICES][7],maps[BASE_CHOICES],callbacks[5];
    u32 events[ROTATION_EVENTS+1][4];
};
static struct lut_choice_page base,strength;
static struct setup_switch_menu preview;
static u32 preview_events[2][ROTATION_EVENTS+1][4];
static u32 first_label,root_focus;
static z72_open_setup_choice open_choice;

static int valid_base(u32 value) { return value<BASE_CHOICES; }
static int valid_preview(u32 value) { return value<=1u; }
static int valid_strength(u32 value) { return value<=LUT_STRENGTH_MAX; }
static struct extension_settings_file base_config=Z72_EXTENSION_SETTINGS("LUTBASE",0x31424c50u,valid_base);
static struct extension_settings_file preview_config=Z72_EXTENSION_SETTINGS("LUTVIEW",0x3156504cu,valid_preview);
static struct extension_settings_file strength_config=Z72_EXTENSION_SETTINGS("LUTSTR",0x3153544cu,valid_strength);

void cloud_lut_load_settings(void)
{
    int value=extension_settings_select(&base_config);
    cloud_set_lut_base(value>=0 ? (u32)value : CLOUD_PC_STANDARD_INDEX);
    /* Missing LUTVIEW defaults to ON and explicitly saved OFF is zero. */
    cloud_set_lut_preview(extension_settings_select(&preview_config)!=0);
    value=extension_settings_select(&strength_config);
    cloud_set_lut_strength(value>=0 ? (u32)value : LUT_STRENGTH_MAX);
}

static u32 base_label(u32 option)
{
    if(option==CLOUD_LUT_NEUTRAL) return first_label+NEUTRAL;
    /* The stock list has a separator before the Creative Picture Controls. */
    u32 row=option+(option>=PC_CREATIVE_START);
    return ((const u32 (*)[7])PC_ROWS)[row][0];
}

/* Only the parent row abbreviates three-character C 1.70 names. */
static const struct {
    u32 option;
    const unsigned short *name[3];
} short_bases[]={
    {10,{u"",u"",u"普普"}},
    {11,{u"",u"星期",u"星期"}},
    {13,{u"",u"",u"戲劇"}},
    {18,{u"",u"牛仔",u""}},
    {20,{u"",u"棕褐",u"棕褐"}},
    {23,{u"",u"",u"粉紅"}},
    {26,{u"",u"",u"雙色"}}
};
enum { SHORT_BASE_COUNT=sizeof(short_bases)/sizeof(*short_bases) };

static u32 base_status_label(u32 option)
{
    u32 language=FN(0x1073b8a1u,u32,void)();
    if(language==8 || language==9)
        for(u32 i=0;i<SHORT_BASE_COUNT;++i)
            if(short_bases[i].option==option && *short_bases[i].name[language-7])
                return first_label+SHORT_BASE+i;
    return base_label(option);
}

static u32 root_status(void) { return VALUE_DASHES; }

static void set_status_label(const u32 *page,u32 row,u32 label)
{
    if(!page[9] || !FN(0x1063464fu,u32,u32,u32,u32)(page[9],row,0)) return;
    u32 widget=FN(0x1063466du,u32,u32,u32,u32)(page[9],row,0);
    if(!widget || (WORD(widget+0xc)==1 && WORD(widget+8)==label)) return;

    FN(0x106361c9u,void,u32,u32,u32)(widget,label,1);
    unsigned short extent[2]={0};
    const unsigned short *rect=(const void *)(widget+0x10);
    if(!FN(0x1063621bu,u32,u32,unsigned short *)(widget,extent) ||
       !extent[0] || extent[0]>rect[2]-rect[0])
        FN(0x106361c9u,void,u32,u32,u32)(widget,VALUE_DASHES,0);
}

static void root_refresh(const u32 *page)
{
    set_status_label(page,BASE_ROW,base_status_label(cloud_lut_base()));
    set_status_label(page,STRENGTH_ROW,first_label+PERCENT_0+cloud_lut_strength());
}

static void root_init(const u32 *page)
{
    if(FN(0x1063bf77u,u32,void)()!=1)
        FN(0x10638983u,void,const u32 *,u32)(page,ROOT_ID+root_focus);
}

static void base_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+BASE,BASE_ID+cloud_lut_base());
}

static void preview_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+PREVIEW,PREVIEW_ID+!cloud_lut_preview_enabled());
}

static void strength_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+STRENGTH,STRENGTH_ID+cloud_lut_strength());
}

static void refresh_preview_status(void)
{
    root.rows[PREVIEW_ROW][5]=cloud_lut_preview_enabled() ? 0xd2u : 0xd1u;
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=PREVIEW_ROW;
    refresh_preview_status();
    return open_choice(root.header,root.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    const u32 *current=(const void *)WORD(ROTATION_PAGE+0x28);
    return z72_setup_menu_show_child(current,root.header,root.callbacks);
}

static u32 open_preview(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=PREVIEW_ROW;
    return z72_setup_menu_show_child(root.header,preview.header,preview.callbacks);
}

static u32 open_base(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=BASE_ROW;
    return z72_setup_menu_show_child(root.header,base.header,base.callbacks);
}

static u32 open_strength(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=STRENGTH_ROW;
    return z72_setup_menu_show_child(root.header,strength.header,strength.callbacks);
}

static u32 save_preview(u32 enabled)
{
    if(enabled!=cloud_lut_preview_enabled()) {
        if(!extension_settings_save(&preview_config,enabled)) return 1;
        cloud_set_lut_preview(enabled);
        refresh_preview_status();
    }
    return back(0,0,0,0);
}

static u32 preview_on(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save_preview(1);
}

static u32 preview_off(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save_preview(0);
}

static u32 pick_choice(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if(FN(0x1063c2b3u,u32,void)()!=ROTATION_PAGE) return 1;
    u32 option=CLOUD_HALF(ROTATION_PAGE+0x16)+CLOUD_HALF(ROTATION_PAGE+0x18);
    u32 header=WORD(ROTATION_PAGE+0x28);
    if(header==(u32)base.header && valid_base(option)) {
        if(option!=cloud_lut_base()) {
            if(!extension_settings_save(&base_config,option)) return 1;
            cloud_set_lut_base(option);
        }
    } else if(header==(u32)strength.header && valid_strength(option)) {
        if(option!=cloud_lut_strength()) {
            if(!extension_settings_save(&strength_config,option)) return 1;
            cloud_set_lut_strength(option);
        }
    } else return 1;
    return back(0,0,0,0);
}

static void bind_events(u32 events[][4],const void *stock,z72_menu_callback confirm,int child)
{
    z72_style_copy(events,stock,ROTATION_EVENTS*sizeof(events[0]));
    for(u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *event=events[i];
        if(event[0]==0x257u || event[0]==0x25cu || event[0]==0x27du || event[0]==0x252u) {
            event[1]=event[0]==0x252u && confirm==pick_choice ? 0 : (u32)confirm;
            event[2]=0;
            event[3]=0x430u;
        } else if(event[0]==0x256u || event[0]==0x271u || event[0]==0x2cfu || event[0]==0x27fu) {
            event[1]=child ? (u32)back : 0;
            event[2]=0;
            event[3]=child ? 0x430u : 0x431u;
        }
    }
    z72_f2_add_right(events,ROTATION_EVENTS,(u32)confirm,0x430u);
}

static void bind_choice(struct lut_choice_page *page,const u32 *stock,const void *events,
                        u32 title,u32 id,u32 count,void (*init)(const u32 *))
{
    z72_style_copy(page->header,stock,sizeof(page->header));
    /* Match the stock Picture Control list flags and keep the seven-row layout. */
    page->header[0]&=~HIDE_NATIVE_SCROLLBAR;
    z72_style_copy(page->title,(const void *)stock[2],sizeof(page->title));
    z72_style_copy(page->callbacks,(const void *)0x10969c14u,sizeof(page->callbacks));
    page->title[0]=first_label+title;
    page->title[1]=1;
    page->header[1]=0x1187c560u;
    page->header[2]=(u32)page->title;
    page->header[3]=(u32)page->rows;
    page->header[4]=(u32)page->maps;
    page->header[5]=(7u<<16)|count;
    page->callbacks[0]=(u32)init;
    bind_events(page->events,events,pick_choice,1);
    for(u32 option=0;option<count;++option) {
        u32 *item=page->rows[option];
        z72_style_copy(item,(const void *)stock[3],sizeof(page->rows[0]));
        item[0]=title==BASE ? base_label(option) : first_label+PERCENT_0+option;
        item[1]=item[2]=0xffffu;
        item[6]=id+option;
        page->maps[option]=(u32)page->events;
    }
}

static struct z72_menu_page bind_page(u32 label,z72_open_setup_choice opener)
{
    const u32 *setup=(const void *)Z72_SETUP_MENU,*stock=(const void *)0xb18545fcu;
    const void *events=(const void *)WORD(stock[4]);
    first_label=label;
    open_choice=opener;

    z72_style_copy(root.header,setup,sizeof(root.header));
    z72_style_copy(root.layout,(const void *)setup[1],sizeof(root.layout));
    z72_style_copy(root.title,(const void *)stock[2],sizeof(root.title));
    z72_style_copy(root.callbacks,(const void *)0x10969c14u,sizeof(root.callbacks));
    root.layout[0]=ROOT_ROWS;
    root.title[0]=label+TITLE;
    root.title[1]=1;
    root.header[1]=(u32)root.layout;
    root.header[2]=(u32)root.title;
    root.header[3]=(u32)root.rows;
    root.header[4]=(u32)root.maps;
    root.header[5]=(ROOT_ROWS<<16)|ROOT_ROWS;
    root.callbacks[0]=(u32)root_init;
    root.callbacks[4]=(u32)root_refresh;
    const z72_menu_callback openers[]={open_preview,open_base,open_strength};
    for(u32 row=0;row<ROOT_ROWS;++row) {
        u32 *item=root.rows[row];
        z72_style_copy(item,(const void *)setup[3],sizeof(root.rows[0]));
        item[0]=label+PREVIEW+row;
        item[1]=item[2]=0xffffu;
        item[3]=0;
        item[4]=0x1001u;
        item[5]=VALUE_DASHES;
        item[6]=ROOT_ID+row;
        root.maps[row]=(u32)root.events[row];
        bind_events(root.events[row],events,openers[row],0);
    }

    bind_choice(&base,stock,events,BASE,BASE_ID,BASE_CHOICES,base_init);
    bind_choice(&strength,stock,events,STRENGTH,STRENGTH_ID,LUT_STRENGTH_MAX+1,strength_init);

    const z72_menu_callback actions[]={preview_on,preview_off};
    setup_switch_prepare(&preview,PREVIEW_ID,actions,preview_init);
    preview.title[0]=label+PREVIEW;
    preview.title[1]=1;
    for(u32 row=0;row<2;++row) {
        bind_events(preview_events[row],preview.events[row],actions[row],1);
        preview.maps[row]=(u32)preview_events[row];
    }
    return (struct z72_menu_page){root.header,root.callbacks};
}

static const unsigned short *text(u32 language,u32 offset)
{
    static const unsigned short *const labels[][PERCENT_0]={
        {u"3D LUT",u"Live preview",u"Base Picture Control",u"Strength",u"Neutral"},
        {u"3D LUT",u"取景预览",u"基础照片风格",u"强度",u"中性"},
        {u"3D LUT",u"取景預覽",u"基礎照片風格",u"強度",u"中性"}
    };
    static const unsigned short *const percentages[]={
        u"0%",u"10%",u"20%",u"30%",u"40%",u"50%",u"60%",u"70%",u"80%",u"90%",u"100%"
    };
    _Static_assert(PERCENT_0+sizeof(percentages)/sizeof(*percentages)==SHORT_BASE,
                   "LUT percentages precede the short base names");
    _Static_assert(SHORT_BASE+SHORT_BASE_COUNT==CLOUD_LUT_MENU_LABEL_COUNT,
                   "LUT menu labels precede the notices");
    if(offset>=SHORT_BASE) return short_bases[offset-SHORT_BASE].name[language];
    return offset<PERCENT_0 ? labels[language][offset] : percentages[offset-PERCENT_0];
}

const struct z72_feature_setup cloud_lut_menu={
    .group=Z72_PHOTO_GROUP,.label_count=CLOUD_LUT_MENU_LABEL_COUNT,.label=text,
    .open=open,.value=root_status,.bind_page=bind_page,.menu_font=&cloud_lut_font,
    .help_text={
        u"Select an L slot in Set Picture\nControl to grade JPEGs. Active LUTs\nlimit release to single frame or\none shot per self-timer countdown.",
        u"在设定优化校准中选 L 槽，给 JPEG\n套色。使用 L 槽时不能连拍，自拍\n每次倒计时只拍一张。",
        u"在設定 Picture Control 中選 L 槽，\n為 JPEG 套色。使用 L 槽時無法連拍，\n自拍每次倒數只拍一張。",
    }
};
