/* SPDX-License-Identifier: MIT */
#include "gallery.h"
#include "features.h"
#include "menu_font.h"
#include "menu_fallback_glyphs.h"
#include "menu_input.h"
#include "setup_switch.h"
#include "font.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL

enum { GALLERY_ROOT_ID=0x2ed8u, GALLERY_SWITCH_ID=0x2ee0u, GALLERY_HINT_ID=0x0a27u,
       GALLERY_STATUS_ID=GALLERY_HINT_ID+2u };
enum { TITLE, REFRESH, HINT_IP, HINT_AP, STATUS_OFF, STATUS_WAIT, STATUS_READY, STATUS_RETRY,
       STATUS_ERROR, STATUS_LARGE, STATUS_NATIVE, STATUS_SAVE_ERROR, LABEL_COUNT };
static struct {
    u32 header[6],layout[4],title[48],rows[2][7],maps[2];
    u32 events[2][ROTATION_EVENTS][4],callbacks[5];
} root;
static struct setup_switch_menu toggle;
static u32 first_label,root_focus;
static z72_open_setup_choice open_page;
static const struct z72_feature_setup setup;

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Browser gallery",u"Refresh status",u"Open the camera IP address.",
         u"AP default: http://192.168.1.1/",u"Off",u"Waiting for Wi-Fi",u"Gallery ready",
         u"Network retry in progress",u"Gallery could not start",u"TCP send buffer: 4 MiB",
         u"TCP send buffer: native",u"Settings could not be saved"},
        {u"浏览器相册",u"刷新状态",u"访问相机 IP",u"热点默认：http://192.168.1.1/",
         u"关闭",u"等待 Wi-Fi 连接",u"相册已就绪",u"正在重试网络",u"相册启动失败",
         u"TCP 发送缓冲：4 MiB",u"TCP 发送缓冲：原厂",u"设置保存失败"},
        {u"瀏覽器相簿",u"重整狀態",u"請存取相機 IP",u"熱點預設：http://192.168.1.1/",
         u"關閉",u"等待 Wi-Fi 連線",u"相簿已就緒",u"正在重試網路",u"相簿啟動失敗",
         u"TCP 傳送緩衝：4 MiB",u"TCP 傳送緩衝：原廠",u"設定儲存失敗"}
    };
    return labels[language][offset];
}

static u32 value(void) { return gallery_enabled() ? 0xd2u : 0xd1u; }

static u32 status_text(void)
{
    switch (gallery_last_change()) {
    case GALLERY_START_FAILED: return first_label+STATUS_ERROR;
    case GALLERY_SAVE_FAILED: return first_label+STATUS_SAVE_ERROR;
    default: break;
    }
    u32 buffer,stage=gallery_status(&buffer);
    switch (stage) {
    case GALLERY_OFF: return first_label+STATUS_OFF;
    case GALLERY_LISTEN:
    case GALLERY_SERVE:
        if (buffer==GALLERY_BUFFER_LARGE) return first_label+STATUS_LARGE;
        if (buffer==GALLERY_BUFFER_NATIVE) return first_label+STATUS_NATIVE;
        return first_label+STATUS_READY;
    case GALLERY_SOCKET_ERROR: return first_label+STATUS_RETRY;
    case GALLERY_TASK_ERROR: return first_label+STATUS_ERROR;
    default: return first_label+STATUS_WAIT;
    }
}

static int root_active(void)
{
    return WORD(ROTATION_PAGE)==2 && WORD(ROTATION_PAGE+0x28)==(u32)root.header &&
           WORD(ROTATION_PAGE+0x24)!=0;
}

void gallery_menu_poll(void)
{
    static u32 last_poll;
    if (!root_active()) return;
    u32 now=CALL(0x1062e59du,u32,void)();
    if (now-last_poll<100u) return;
    last_poll=now;
    if (status_text()!=__atomic_load_n(&root.title[32],__ATOMIC_ACQUIRE))
        z72_menu_input_wake();
}

static u32 route_input(u32 event,u32 message,u32 c,u32 d,z72_menu_input_fn native)
{
    u32 result=native(event,message,c,d);
    if (event!=3 || !root_active()) return result;
    u32 text=status_text();
    if (text==__atomic_load_n(&root.title[32],__ATOMIC_ACQUIRE) ||
        CALL(0x1063c2b3u,u32,void)()!=ROTATION_PAGE || CALL(0x106355a1u,u32,void)()) return result;
    const u32 *page=(const u32 *)ROTATION_PAGE;
    if (!page[3]) return result;
    u32 widget=CALL(0x10635cefu,u32,u32,u32)(GALLERY_STATUS_ID,page[3]);
    if (!widget) return result;
    CALL(0x106361c9u,void,u32,u32,u32)(widget,text,1);
    __atomic_store_n(&root.title[32],text,__ATOMIC_RELEASE);
    CALL(0x1061db49u,void,const u32 *)(page);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    return result;
}

static const struct z72_menu_input_client menu_input={.active=root_active,.route=route_input};

static void prepare_root(u32 focus)
{
    root_focus=focus;
    root.rows[0][5]=value();
    __atomic_store_n(&root.title[32],status_text(),__ATOMIC_RELEASE);
}

static void root_init(const u32 *page)
{
    u32 id=GALLERY_ROOT_ID+root_focus;
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,id);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void toggle_init(const u32 *page)
{
    setup_switch_page_init(page,first_label+TITLE,GALLERY_SWITCH_ID+!gallery_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    prepare_root(0);
    return open_page(root.header,root.callbacks);
}

static u32 enter_toggle(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return z72_setup_menu_show_child(root.header,toggle.header,toggle.callbacks);
}

static u32 refresh(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    prepare_root(1);
    return z72_setup_menu_show_child(root.header,root.header,root.callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    prepare_root(0);
    return z72_setup_menu_show_child(toggle.header,root.header,root.callbacks);
}

static u32 confirm(int enabled)
{
    if (WORD(ROTATION_PAGE+0x28)!=(u32)toggle.header) return 1;
    gallery_change_enabled(enabled);
    z72_setup_menu_refresh_status(&setup);
    return back(0,0,0,0);
}

static u32 on(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d; return confirm(1); }
static u32 off(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d; return confirm(0); }

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu,*parent=(const u32 *)Z72_SETUP_MENU;
    const u32 *native_title=(const u32 *)stock[2],*rows=(const u32 *)parent[3];
    const u32 *events=(const u32 *)((const u32 *)stock[4])[0];
    const u32 *callbacks=(const u32 *)0x10969c14u;
    const z72_menu_callback picks[]={enter_toggle,refresh},switch_actions[]={on,off};
    first_label=text;
    open_page=opener;
    for (u32 i=0;i<6;++i) root.header[i]=stock[i];
    root.header[0]=parent[0];
    root.layout[0]=2;
    for (u32 i=1;i<4;++i) root.layout[i]=((const u32 *)parent[1])[i];
    root.header[1]=(u32)root.layout;
    root.header[2]=(u32)root.title;
    root.header[3]=(u32)root.rows;
    root.header[4]=(u32)root.maps;
    for (u32 i=0;i<16;++i) root.title[i]=native_title[i];
    root.title[0]=text+TITLE;
    root.title[1]=1;
    for (u32 line=0;line<3;++line) {
        u32 *hint=root.title+16+8*line;
        for (u32 i=0;i<8;++i) hint[i]=root.title[i];
        hint[0]=text+HINT_IP+line;
        hint[4]=((276u+44u*line)<<16)|78u;
        hint[5]=((316u+44u*line)<<16)|696u;
        hint[7]=(GALLERY_HINT_ID+line)<<16;
    }
    setup_switch_prepare(&toggle,GALLERY_SWITCH_ID,switch_actions,toggle_init);
    toggle.title[0]=text+TITLE;
    toggle.title[1]=1;
    for (u32 row=0;row<2;++row) {
        u32 *item=root.rows[row];
        for (u32 col=0;col<7;++col) item[col]=rows[row*7+col];
        item[0]=text+row;
        item[1]=item[2]=0xffffu;
        item[3]=0;
        item[4]=0x1001u;
        item[5]=row ? 0xd7u : value();
        item[6]=GALLERY_ROOT_ID+row;
        root.maps[row]=(u32)root.events[row];
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=root.events[row][i];
            for (u32 col=0;col<4;++col) entry[col]=events[i*4+col];
            u32 code=entry[0];
            if (code==0x257 || code==0x25c || code==0x27d || code==0x252) {
                entry[1]=(u32)picks[row]; entry[2]=0; entry[3]=0x430;
            }
            if (code==0x256 || code==0x271 || code==0x2cf || code==0x27f) {
                entry[1]=entry[2]=0; entry[3]=0x431;
            }
            u32 *child=toggle.events[row][i];
            code=child[0];
            if (code==0x256 || code==0x271 || code==0x2cf || code==0x27f) {
                child[1]=(u32)back; child[2]=0; child[3]=0x430;
            }
        }
    }
    for (u32 i=1;i<5;++i) root.callbacks[i]=callbacks[i];
    root.callbacks[0]=(u32)root_init;
    return (struct z72_menu_page){root.header,root.callbacks};
}

static const unsigned short font_labels[]={TITLE,REFRESH,HINT_IP,STATUS_READY,STATUS_ERROR,
                                           STATUS_LARGE,STATUS_NATIVE};
static const struct z72_menu_font font={
    gallery_glyphs,sizeof(gallery_glyphs)/sizeof(*gallery_glyphs),
    font_labels,sizeof(font_labels)/sizeof(*font_labels)
};
static const struct z72_feature_setup setup={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,.open=open,.value=value,
    .bind_page=bind_page,.menu_font=&font,
    .help_text={
        u"Browse and download photos in a\nbrowser on a device connected to\nthe camera's Wi-Fi.",
        u"用设备连接相机 Wi-Fi，在浏览器\n中浏览和下载照片。",
        u"用裝置連接相機 Wi-Fi，在瀏覽器\n中瀏覽和下載相片。",
    }
};

static void install(void)
{
    gallery_service_bind();
    gallery_restore_settings();
    z72_setup_menu_refresh_status(&setup);
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_browser_gallery={
    .prepare_hooks=gallery_service_prepare,.load_settings=gallery_load_settings,
    .install_hooks=install,.setup=&setup,.menu_input=&menu_input,.holds_wifi=gallery_enabled
};
