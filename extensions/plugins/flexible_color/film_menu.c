/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "menu_font.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"
#include "jpeg_pipeline.h"
#include "services.h"
#include "../live_lut/film_grain.h"
#include "grain_glyphs.h"

typedef z72_u32 u32;
enum { TITLE, GRAIN, STRENGTH, SIZE, BIAS, LEVEL_1, LEVEL_2, LEVEL_3,
       NOTICE, COMBINED_NOTICE, LABEL_COUNT };
enum { GRAIN_ROW, STRENGTH_ROW, SIZE_ROW, BIAS_ROW, ROOT_ROWS };
enum { ROOT_ID=0x36d0u, GRAIN_ID=0x36d4u, STRENGTH_ID=0x36d6u, SIZE_ID=0x36d9u, BIAS_ID=0x36dcu,
       LEVEL_ROWS=FILM_GRAIN_HIGH-FILM_GRAIN_LOW+1u };

struct film_list {
    u32 header[6],title[24],rows[ROOT_ROWS][7],maps[ROOT_ROWS],callbacks[5];
    u32 events[ROTATION_EVENTS+1][4];
};
static struct film_list root,strength,size,bias;
static struct setup_switch_menu grain;
static u32 grain_events[2][ROTATION_EVENTS+1][4],root_layout[4];
static u32 first_label,root_focus;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup film_menu;

static u32 notice_label(int combined)
{
    return first_label ? first_label+(combined ? COMBINED_NOTICE : NOTICE) : 0u;
}

static int valid_switch(u32 value) { return value<=1u; }
static int valid_level(u32 value) { return value>=FILM_GRAIN_LOW && value<=FILM_GRAIN_HIGH; }
static struct extension_settings_file grain_config=Z72_EXTENSION_SETTINGS("GRAIN",0x314e5247u,valid_switch);
static struct extension_settings_file level_config=Z72_EXTENSION_SETTINGS("GRAINLV",0x31564c47u,valid_level);
static struct extension_settings_file size_config=Z72_EXTENSION_SETTINGS("GRAINSZ",0x315a5347u,valid_level);
static struct extension_settings_file bias_config=Z72_EXTENSION_SETTINGS("GRAINMID",0x31444d47u,valid_level);

static const struct film_option {
    struct film_list *page;
    struct extension_settings_file *file;
    u32 (*get)(void);
    void (*set)(u32);
    u32 default_value;
} options[]={
    {&strength,&level_config,full_grain_level,full_set_grain_level,FILM_GRAIN_MEDIUM},
    {&size,&size_config,full_grain_size,full_set_grain_size,FILM_GRAIN_FINE},
    {&bias,&bias_config,full_grain_bias,full_set_grain_bias,FILM_GRAIN_BIAS_DEFAULT}
};

static void load_settings(void)
{
    for(u32 i=0;i<ROOT_ROWS-1;++i) {
        const struct film_option *option=&options[i];
        int value=extension_settings_select(option->file);
        option->set(value<0 ? option->default_value : (u32)value);
    }
    full_set_grain(extension_settings_select(&grain_config)==1);
}

static u32 status(void)
{
    return full_grain_enabled() ? Z72_VALUE_ON : Z72_VALUE_OFF;
}

static void refresh_root(void)
{
    z72_value_image(root.rows[GRAIN_ROW],status());
    for(u32 row=STRENGTH_ROW;row<ROOT_ROWS;++row)
        z72_value_image(root.rows[row],z72_value_digit(options[row-STRENGTH_ROW].get()));
}

static void init_root(const u32 *page)
{
    if(Z72_SWITCH_CALL(0x1063bf77u,u32,void)()!=1)
        Z72_SWITCH_CALL(0x10638983u,void,const u32 *,u32)(page,ROOT_ID+root_focus);
}

static void init_grain(const u32 *page)
{
    setup_switch_page_init(page,first_label+GRAIN,GRAIN_ID+!full_grain_enabled());
}

static void init_strength(const u32 *page)
{
    setup_switch_page_init(page,first_label+STRENGTH,STRENGTH_ID+full_grain_level()-FILM_GRAIN_LOW);
}

static void init_size(const u32 *page)
{
    setup_switch_page_init(page,first_label+SIZE,SIZE_ID+full_grain_size()-FILM_GRAIN_FINE);
}

static void init_bias(const u32 *page)
{
    setup_switch_page_init(page,first_label+BIAS,BIAS_ID+full_grain_bias()-FILM_GRAIN_BIAS_MIN);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    root_focus=GRAIN_ROW;
    refresh_root();
    return open_choice(root.header,root.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    const u32 *current=(const void *)Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    return z72_setup_menu_show_child(current,root.header,root.callbacks);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    if(Z72_SWITCH_CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE) return 1;
    const volatile unsigned short *cursor=(const void *)(ROTATION_PAGE+0x16);
    u32 row=cursor[0]+cursor[1];
    u32 header=Z72_SWITCH_WORD(ROTATION_PAGE+0x28);
    if(header==(u32)root.header && row<ROOT_ROWS) {
        root_focus=row;
        if(row==GRAIN_ROW) return z72_setup_menu_show_child(root.header,grain.header,grain.callbacks);
        const struct film_list *list=options[row-STRENGTH_ROW].page;
        return z72_setup_menu_show_child(root.header,list->header,list->callbacks);
    }
    if(header==(u32)grain.header && row<2u) {
        u32 enabled=row==0;
        if(enabled!=full_grain_enabled()) {
            if(enabled && !full_grain_ready()) return 1;
            if(!extension_settings_save(&grain_config,enabled)) return 1;
            full_set_grain(enabled);
            z72_photo_menu_refresh_status(&film_menu);
        }
    } else {
        const struct film_option *option=options;
        while(option<options+ROOT_ROWS-1 && header!=(u32)option->page->header) ++option;
        if(option==options+ROOT_ROWS-1 || row>=LEVEL_ROWS) return 1;
        u32 value=FILM_GRAIN_LOW+row;
        if(value!=option->get()) {
            if(!extension_settings_save(option->file,value)) return 1;
            option->set(value);
        }
    }
    full_update_grain();
    refresh_root();
    return back(0,0,0,0);
}

static void bind_events(u32 events[][4],const void *source,int child)
{
    Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32)(events,source,ROTATION_EVENTS*sizeof(events[0]));
    for(u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *event=events[i];
        switch(event[0]) {
        case 0x257: case 0x25c: case 0x27d:
            event[1]=(u32)pick; event[2]=0; event[3]=0x430u;
            break;
        case 0x252:
            event[1]=event[2]=0; event[3]=0x430u;
            break;
        case 0x256: case 0x271: case 0x2cf: case 0x27f:
            event[1]=child ? (u32)back : 0; event[2]=0; event[3]=child ? 0x430u : 0x431u;
            break;
        }
    }
    z72_f2_add_right(events,ROTATION_EVENTS,(u32)pick,0x430u);
}

static void bind_list(struct film_list *page,const u32 *stock,const u32 *choice,
                      const void *events,u32 rows,u32 id,u32 title,u32 label,
                      u32 layout,void (*init)(const u32 *))
{
    void (*copy)(void *,const void *,u32)=(void *)0x10360facu;
    copy(page->header,stock,sizeof(page->header));
    copy(page->title,(const void *)choice[2],sizeof(page->title));
    copy(page->callbacks,(const void *)0x10969c14u,sizeof(page->callbacks));
    page->title[0]=first_label+title;
    page->title[1]=1;
    page->header[1]=layout;
    page->header[2]=(u32)page->title;
    page->header[3]=(u32)page->rows;
    page->header[4]=(u32)page->maps;
    page->header[5]=(rows<<16)|rows;
    page->callbacks[0]=(u32)init;
    bind_events(page->events,events,page!=&root);
    for(u32 row=0;row<rows;++row) {
        u32 *item=page->rows[row];
        copy(item,(const void *)stock[3],sizeof(page->rows[0]));
        item[0]=first_label+label+row;
        item[1]=item[2]=item[5]=0xffffu;
        item[3]=0;
        item[4]=0x1000u;
        item[6]=id+row;
        page->maps[row]=(u32)page->events;
    }
}

static struct z72_menu_page bind_page(u32 label,z72_open_setup_choice opener)
{
    const u32 *setup=(const void *)Z72_SETUP_MENU,*choice=(const void *)0xb18545fcu;
    const void *events=(const void *)Z72_SWITCH_WORD(choice[4]);
    first_label=label;
    open_choice=opener;
    Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32)(root_layout,(const void *)setup[1],sizeof(root_layout));
    root_layout[0]=ROOT_ROWS;
    bind_list(&root,setup,choice,events,ROOT_ROWS,ROOT_ID,TITLE,GRAIN,(u32)root_layout,init_root);
    bind_list(&strength,choice,choice,events,LEVEL_ROWS,STRENGTH_ID,STRENGTH,LEVEL_1,0x1187c510u,init_strength);
    bind_list(&size,choice,choice,events,LEVEL_ROWS,SIZE_ID,SIZE,LEVEL_1,0x1187c510u,init_size);
    bind_list(&bias,choice,choice,events,LEVEL_ROWS,BIAS_ID,BIAS,LEVEL_1,0x1187c510u,init_bias);
    const z72_menu_callback actions[]={pick,pick};
    setup_switch_prepare(&grain,GRAIN_ID,actions,init_grain);
    grain.title[0]=label+GRAIN;
    grain.title[1]=1;
    for(u32 row=0;row<2;++row) {
        bind_events(grain_events[row],grain.events[row],1);
        grain.maps[row]=(u32)grain_events[row];
    }
    refresh_root();
    return (struct z72_menu_page){root.header,root.callbacks};
}

static const unsigned short *text(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Film simulation",u"Film grain",u"Grain strength",u"Coarseness",u"Mid-tone bias",u"1",u"2",u"3",
         u"Film simulation...",u"3D LUT + Film simulation..."},
        {u"胶片模拟",u"胶片颗粒",u"颗粒强度",u"颗粒粗细",u"中间调偏向",u"1",u"2",u"3",
         u"胶片模拟中...",u"3D LUT + 胶片模拟中…"},
        {u"底片模擬",u"底片顆粒",u"顆粒強度",u"顆粒粗細",u"中間調偏向",u"1",u"2",u"3",
         u"底片模擬中...",u"3D LUT + 底片模擬中…"}
    };
    return labels[language][offset];
}

static const struct z72_menu_glyph glyphs[]={
    {0,207,0x109f3a34u},
    {0x0020,14,0x109f3b03u}, /* space */
    {0x002b,sizeof(grain_u002b),(u32)grain_u002b},
    {0x002e,36,0x109f3eb1u}, /* . */
    {0x0033,172,0x109f4055u}, /* 3 */
    {0x0044,108,0x109f470bu}, /* D */
    {0x004c,sizeof(grain_u004c),(u32)grain_u004c},
    {0x0054,54,0x1098805au}, /* T */
    {0x0055,sizeof(grain_u0055),(u32)grain_u0055},
    {0x2026,71,0x10a4289eu}, /* … */
    {0x4e2d,sizeof(grain_u4e2d),(u32)grain_u4e2d},
    {0x504f,sizeof(grain_u504f),(u32)grain_u504f},
    {0x5411,sizeof(grain_u5411),(u32)grain_u5411},
    {0x5e95,sizeof(grain_u5e95),(u32)grain_u5e95},
    {0x5ea6,sizeof(grain_u5ea6),(u32)grain_u5ea6},
    {0x5f37,sizeof(grain_u5f37),(u32)grain_u5f37},
    {0x5f3a,sizeof(grain_u5f3a),(u32)grain_u5f3a},
    {0x62df,sizeof(grain_u62df),(u32)grain_u62df},
    {0x64ec,sizeof(grain_u64ec),(u32)grain_u64ec},
    {0x6a21,sizeof(grain_u6a21),(u32)grain_u6a21},
    {0x7247,sizeof(grain_u7247),(u32)grain_u7247},
    {0x7c92,sizeof(grain_u7c92),(u32)grain_u7c92},
    {0x7c97,sizeof(grain_u7c97),(u32)grain_u7c97},
    {0x7d30,sizeof(grain_u7d30),(u32)grain_u7d30},
    {0x7ec6,sizeof(grain_u7ec6),(u32)grain_u7ec6},
    {0x80f6,sizeof(grain_u80f6),(u32)grain_u80f6},
    {0x8abf,sizeof(grain_u8abf),(u32)grain_u8abf},
    {0x8c03,sizeof(grain_u8c03),(u32)grain_u8c03},
    {0x9593,sizeof(grain_u9593),(u32)grain_u9593},
    {0x95f4,sizeof(grain_u95f4),(u32)grain_u95f4},
    {0x9846,sizeof(grain_u9846),(u32)grain_u9846},
    {0x9897,sizeof(grain_u9897),(u32)grain_u9897},
};
static const unsigned short font_labels[]={TITLE,GRAIN,STRENGTH,SIZE,BIAS,NOTICE,COMBINED_NOTICE};
static const struct z72_menu_font font={
    glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,sizeof(font_labels)/sizeof(*font_labels)
};

static const struct z72_feature_setup film_menu={
    .group=Z72_PHOTO_GROUP,.menu_font=&font,.label_count=LABEL_COUNT,.label=text,
    .open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Add grain to JPEGs. Works with\nstock Picture Controls and 3D LUTs.\nContinuous release switches to\nsingle frame. Self-timer takes\none shot per countdown.",
        u"为 JPEG 添加颗粒。可搭配原厂优\n化校准或 3D LUT。开启后不能连拍，\n自拍每次倒计时只拍一张。",
        u"為 JPEG 加上顆粒。可搭配原廠\nPicture Control 或 3D LUT。啟用後\n無法連拍，自拍每次倒數只拍一張。",
    }
};

static void register_services(struct z72_services *services)
{
    services->film_label=notice_label;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_film_simulation={
    .register_services=register_services,
    .setup=&film_menu,.load_settings=load_settings,
};
