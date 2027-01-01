/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "focus_assist.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL
enum { ROOT, ENABLE, DIRECTION, INDICATOR, RANGEFINDER, PAGE_COUNT, ROOT_ROWS=4 };
enum { TITLE, ENABLE_TITLE, DIRECTION_TITLE, INDICATOR_TITLE, RANGEFINDER_TITLE, NIKON, REVERSED, LABEL_COUNT };
enum { FIRST_ID=0x3690u, RANGEFINDER_ID=0x37f0u, DIRECTION_SLOT=285u };
static int valid(u32 value) { return value<=1u; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("MFASSIST",0x3153464du,valid);
static struct extension_settings_file rangefinder_config=Z72_EXTENSION_SETTINGS("MFRANGE",0x3152464du,valid);
static struct {
    u32 header[6],title[24],rows[ROOT_ROWS][7],maps[ROOT_ROWS];
    u32 events[ROOT_ROWS][ROTATION_EVENTS+1][4];
} pages[PAGE_COUNT];
static u32 callbacks[5],root_layout[4],view,root_row;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup focus_menu;

static void apply(const u32 *words,u32 count)
{
    (void)count;
    mf_assist_set_enabled(words[0]);
}

static void apply_rangefinder(const u32 *words,u32 count)
{
    (void)count;
    mf_rangefinder_set_enabled(words[0]);
}

static const u32 defaults[]={1};
static const struct extension_settings_profile profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {.file=&rangefinder_config,.defaults=defaults,.count=1,.apply=apply_rangefinder},
    {0},
};

static u32 status(void) { return mf_assist_enabled() ? Z72_VALUE_ON : Z72_VALUE_OFF; }
static u32 page_id(u32 id) { return id==RANGEFINDER ? RANGEFINDER_ID : FIRST_ID+4u*id; }

static void refresh_root(void)
{
    u32 (*rows)[7]=pages[ROOT].rows;
    z72_value_image(rows[0],status());
    z72_value_image(rows[1],Z72_VALUE_NONE);
    if (WORD(0xb20287b8u+12u*DIRECTION_SLOT)) {
        CALL(0x10636a07u,void,const char *,u32,u32)(
            mf_ring_option_enabled(MF_RING_REVERSED) ? "R" : "N",DIRECTION_SLOT,2);
        rows[1][4]=0x1009u;
        rows[1][5]=DIRECTION_SLOT;
    }
    z72_value_image(rows[2],mf_ring_option_enabled(MF_RING_PERSISTENT) ? Z72_VALUE_ON : Z72_VALUE_OFF);
    z72_value_image(rows[3],mf_rangefinder_enabled() ? Z72_VALUE_ON : Z72_VALUE_OFF);
}

static void init(const u32 *page)
{
    u32 row=root_row;
    if (view==ENABLE) row=!mf_assist_enabled();
    if (view==DIRECTION) row=mf_ring_option_enabled(MF_RING_REVERSED);
    if (view==INDICATOR) row=!mf_ring_option_enabled(MF_RING_PERSISTENT);
    if (view==RANGEFINDER) row=!mf_rangefinder_enabled();
    setup_switch_page_init(page,pages[view].title[0],page_id(view)+row);
}

static u32 show(u32 next)
{
    u32 prior=view;
    if (next==ROOT) refresh_root();
    view=next;
    u32 result=z72_setup_menu_show_child(pages[prior].header,pages[next].header,callbacks);
    if (result) view=prior;
    return result;
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    view=root_row=0;
    refresh_root();
    return open_choice(pages[ROOT].header,callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return show(ROOT);
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    if (WORD(ROTATION_PAGE+0x28)!=(u32)pages[view].header) return 1;
    const volatile unsigned short *cursor=(const volatile unsigned short *)(ROTATION_PAGE+0x16);
    u32 row=cursor[0]+cursor[1];
    if (row>=(view==ROOT ? ROOT_ROWS : 2u)) return 1;
    if (view==ROOT) {
        root_row=row;
        return show(row+1u);
    }
    if (view==ENABLE) {
        if (!extension_settings_save(&config,!row)) return 1;
        z72_photo_menu_refresh_status(&focus_menu);
    } else if (view==DIRECTION) {
        if (!mf_ring_save_option(MF_RING_REVERSED,row!=0)) return 1;
    } else if (view==RANGEFINDER) {
        if (!extension_settings_save(&rangefinder_config,!row)) return 1;
    } else if (!mf_ring_save_option(MF_RING_PERSISTENT,row==0)) return 1;
    return show(ROOT);
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu,*list=(const u32 *)Z72_SETUP_MENU;
    const u32 *stock_rows=(const u32 *)stock[3],*maps=(const u32 *)stock[4];
    void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    open_choice=opener;
    copy(root_layout,(const void *)list[1],sizeof(root_layout));
    root_layout[0]=ROOT_ROWS;
    copy(callbacks,(const void *)0x10969c14u,sizeof(callbacks));
    callbacks[0]=(u32)init;
    for (u32 id=0;id<PAGE_COUNT;++id) {
        u32 count=id==ROOT ? ROOT_ROWS : 2u;
        u32 *header=pages[id].header,*title=pages[id].title;
        copy(title,(const void *)stock[2],sizeof(pages[id].title));
        title[0]=text+id;
        title[1]=1;
        header[0]=id==ROOT ? list[0] : stock[0];
        header[1]=id==ROOT ? (u32)root_layout : stock[1];
        header[2]=(u32)title;
        header[3]=(u32)pages[id].rows;
        header[4]=(u32)pages[id].maps;
        header[5]=(count<<16)|count;
        for (u32 row=0;row<count;++row) {
            u32 *item=pages[id].rows[row];
            copy(item,id==ROOT ? (const u32 *)list[3] : stock_rows+7u*row,sizeof(pages[id].rows[row]));
            if (id==ROOT) item[0]=text+ENABLE_TITLE+row;
            if (id==DIRECTION) item[0]=text+NIKON+row;
            item[1]=item[2]=0xffffu;
            item[6]=page_id(id)+row;
            u32 (*events)[4]=pages[id].events[row];
            pages[id].maps[row]=(u32)events;
            copy(events,(const void *)maps[id==ROOT ? 0 : row],ROTATION_EVENTS*sizeof(events[0]));
            for (u32 i=0;i<ROTATION_EVENTS;++i) {
                u32 *event=events[i],code=event[0];
                if (code==0x257 || code==0x25c || code==0x27d || (id==ROOT && code==0x252)) {
                    event[1]=(u32)pick;event[2]=0;event[3]=0x430;
                } else if (code==0x256 || code==0x271 || code==0x2cf || code==0x27f) {
                    event[1]=id==ROOT ? 0 : (u32)back;event[2]=0;event[3]=id==ROOT ? 0x431 : 0x430;
                } else if (code==0x252) {
                    event[1]=event[2]=0;event[3]=0x430;
                }
            }
            if (id==ROOT) z72_f2_add_right(events,ROTATION_EVENTS,(u32)pick,0x430);
        }
    }
    refresh_root();
    return (struct z72_menu_page){pages[ROOT].header,callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[3][LABEL_COUNT-1]={
        {u"Focus assist",u"Focus ring direction",u"Always show direction",u"Electronic rangefinder",
         u"Nikon (N)",u"Reversed (R)"},
        {u"合焦辅助",u"对焦环旋向",u"常显旋向提示",u"电子测距",u"尼康 (N)",u"反向 (R)"},
        {u"合焦輔助",u"對焦環旋向",u"常顯旋向提示",u"電子測距",u"尼康 (N)",u"反向 (R)"}
    };
    return labels[language][offset-1u];
}

static const unsigned short *shortcut_label(u32 language,u32 offset)
{
    (void)offset;
    static const unsigned short *const labels[]={
        u"Toggle focus direction (hold)",u"切换对焦旋向（长按）",u"切換對焦旋向（長按）"
    };
    return labels[language];
}

static void bind_shortcut(u32 text,u32 icons) { (void)icons;mf_ring_action.title=text; }
static const struct z72_menu_resources resources={.labels=1,.label=shortcut_label,.bind=bind_shortcut};

static const struct z72_feature_setup focus_menu={
    .group=Z72_PHOTO_GROUP,.movie=&focus_menu,.labels={u"Non-CPU lens focus assist",u"非 CPU 镜头合焦辅助",u"非 CPU 鏡頭合焦輔助"},
    .label_count=LABEL_COUNT,.label=label,.open=open,.value=status,.bind_page=bind_page,
    .help_text={
        u"Show focus feedback in photo live\nview with a non-CPU lens. Set the\nfocus-ring direction and electronic\nrangefinder options.",
        u"用非 CPU 镜头拍照时，在取景中\n显示合焦提示。可设置对焦环旋向\n和电子测距选项。",
        u"以非 CPU 鏡頭拍照時，在取景中\n顯示對焦提示。可設定對焦環旋向\n和電子測距選項。",
    }
};

static void register_services(struct z72_services *services)
{
    services->mf_session=mf_session;
    services->mf_range=mf_rangefinder_state;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_non_cpu_focus={
    .register_services=register_services,
    .setup=&focus_menu,.settings_profiles=profiles,.observe_display_frame=mf_observe_frame,
    .update_live=mf_before_live,.after_live=mf_after_live,
    .before_live_idle=mf_before_live,.after_live_idle=mf_after_live,
    .load_settings=mf_ring_load,.observe_input=mf_ring_input,.f2=&mf_ring_action,.resources=&resources
};
