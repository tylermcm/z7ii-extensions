/* SPDX-License-Identifier: MIT
 * Native non-modal message bindings from tylermcm's Z 7 II screenshot PR. */
#include "screenshots.h"
#include "diagnostics.h"
#include "display_state.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "features.h"
#include "modules.h"
#include "photo_capture_hooks.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define BYTE Z72_DISPLAY_BYTE
#define WORD Z72_DISPLAY_WORD
enum {
    SHOT_BUTTONS=((1u<<Z72_F2_NATIVE_BUTTONS)-1u) |
        (((1u<<Z72_F2_NAV_BUTTONS)-1u)<<Z72_F2_UP_BUTTON)
};
enum { TITLE=0, SAVED=SHOT_SAVED, NO_FRAME=SHOT_NO_FRAME, FAILED=SHOT_FAILED,
       JPEG_UNCONFIRMED=SHOT_JPEG_UNCONFIRMED, BMP_FAILED=SHOT_BMP_FAILED, LABEL_COUNT };
enum { FORMAT_TITLE, FORMAT_JPEG, FORMAT_BMP, FORMAT_SAVE, FORMAT_LABEL_COUNT };
enum { FORMAT_ROWS=3, FORMAT_FIRST_ROW=0x3760u, FORMAT_STATUS_SLOT=269u };

static u32 buttons,first_label,notice_pending,notice_posted,notice_label,notice_started;
static struct z72_f2_action action;
static u32 formats=SHOT_FORMAT_JPEG,draft_formats;
static const struct z72_feature_setup setup;
static z72_open_setup_choice open_setup;
static struct {
    u32 header[6],title[24],rows[FORMAT_ROWS][7],maps[FORMAT_ROWS];
    u32 events[FORMAT_ROWS][ROTATION_EVENTS+1][4],callbacks[5];
} format_menu;

static int valid(u32 value) { return !(value&~SHOT_BUTTONS); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("SHOTKEY",0x314b4853u,valid);
static int valid_formats(u32 value) { return value && !(value&~SHOT_FORMAT_BOTH); }
static struct extension_settings_file format_config=Z72_EXTENSION_SETTINGS("SHOTFMT",0x31464853u,valid_formats);

u32 screenshots_buttons(void) { return __atomic_load_n(&buttons,__ATOMIC_ACQUIRE); }
u32 screenshots_title(void) { return action.title; }
u32 screenshots_formats(void) { return __atomic_load_n(&formats,__ATOMIC_ACQUIRE); }

static void restore(void)
{
    int value=z72_feature_active(f2_controls) ? extension_settings_select(&config) : -1;
    __atomic_store_n(&buttons,value<0 ? 0 : (u32)value,__ATOMIC_RELEASE);
    value=extension_settings_select(&format_config);
    __atomic_store_n(&formats,valid_formats((u32)value) ? (u32)value : SHOT_FORMAT_JPEG,__ATOMIC_RELEASE);
}

static u32 target(u32 button)
{
    return button<Z72_F2_BUTTONS && (screenshots_buttons()&(1u<<button));
}

static int save(u32 button,u32 assigned)
{
    if (button>=Z72_F2_BUTTONS || !(SHOT_BUTTONS&(1u<<button))) return 0;
    u32 bit=1u<<button,prior=screenshots_buttons();
    u32 value=assigned ? prior|bit : prior&~bit;
    if (value==prior) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&buttons,value,__ATOMIC_RELEASE);
    if (assigned) screenshots_update();
    return 1;
}

int screenshots_button_active(u32 button)
{
    return z72_f2_active_target(&action,button)!=0;
}

static u32 icon(u32 value) { (void)value;return 0xd2u; }
static u32 name(u32 value) { (void)value;return first_label+TITLE; }
static struct z72_f2_action action={
    .target=target,.save=save,.icon=icon,.name=name,.buttons=SHOT_BUTTONS
};

static u32 format_status(void) { return 0xd7u; }

static u32 format_status_text(void)
{
    static const char *const values[]={"--","JPEG","BMP","--"};
    if (!WORD(0xb20287b8u+12u*FORMAT_STATUS_SLOT)) return 0;
    CALL(0x10636a07u,void,const char *,u32,u32)(values[screenshots_formats()],FORMAT_STATUS_SLOT,2);
    return FORMAT_STATUS_SLOT;
}

static u32 checkmark(u32 row) { return draft_formats&(1u<<row) ? 0xd5u : 0xd6u; }

static void format_init(const u32 *page)
{
    u32 focus=FORMAT_FIRST_ROW+!(draft_formats&SHOT_FORMAT_JPEG);
    if (CALL(0x1063bf77u,u32,void)()!=1)
        CALL(0x10638983u,void,const u32 *,u32)(page,focus);
}

static u32 format_open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    draft_formats=screenshots_formats();
    for (u32 row=0;row<2;++row) format_menu.rows[row][5]=checkmark(row);
    return open_setup(format_menu.header,format_menu.callbacks);
}

static u32 toggle_format(u32 row)
{
    if (WORD(ROTATION_PAGE+0x28)!=(u32)format_menu.header) return 1;
    u32 next=draft_formats^(1u<<row);
    if (!next) return 1;
    draft_formats=next;
    setup_set_row_status(ROTATION_PAGE,&format_menu.rows[row][5],row,checkmark(row));
    CALL(0x1061db49u,void,const void *)((const void *)ROTATION_PAGE);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    return 0;
}

static u32 toggle_jpeg(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return toggle_format(0); }
static u32 toggle_bmp(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return toggle_format(1); }

static u32 save_formats(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    if (WORD(ROTATION_PAGE+0x28)!=(u32)format_menu.header || !valid_formats(draft_formats)) return 1;
    if (draft_formats==screenshots_formats()) return 0;
    if (!extension_settings_save(&format_config,draft_formats)) return 1;
    __atomic_store_n(&formats,draft_formats,__ATOMIC_RELEASE);
    z72_setup_menu_refresh_status(&setup);
    return 0;
}

static struct z72_menu_page bind_formats(u32 text,z72_open_setup_choice opener)
{
    const u32 *stock=(const u32 *)0xb18545fcu;
    const u32 *list=(const u32 *)Z72_SETUP_MENU;
    const u32 *events=(const u32 *)WORD(stock[4]);
    const z72_menu_callback actions[]={toggle_jpeg,toggle_bmp,save_formats};
    void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    open_setup=opener;
    copy(format_menu.header,stock,sizeof(format_menu.header));
    copy(format_menu.title,(const void *)stock[2],sizeof(format_menu.title));
    copy(format_menu.callbacks,(const void *)0x10969c14u,sizeof(format_menu.callbacks));
    format_menu.title[0]=text+FORMAT_TITLE;
    format_menu.title[1]=1;
    format_menu.header[0]=list[0];
    format_menu.header[1]=0x1187c510u; /* Native three-row layout. */
    format_menu.header[2]=(u32)format_menu.title;
    format_menu.header[3]=(u32)format_menu.rows;
    format_menu.header[4]=(u32)format_menu.maps;
    format_menu.header[5]=(FORMAT_ROWS<<16)|FORMAT_ROWS;
    format_menu.callbacks[0]=(u32)format_init;
    for (u32 row=0;row<FORMAT_ROWS;++row) {
        u32 *item=format_menu.rows[row];
        copy(item,(const void *)list[3],sizeof(format_menu.rows[row]));
        item[0]=text+FORMAT_JPEG+row;
        item[1]=item[2]=0xffffu;
        item[3]=0;
        item[4]=row==2 ? 0x1000u : 0x1001u;
        item[5]=row==2 ? 0xffffu : 0xd6u;
        item[6]=FORMAT_FIRST_ROW+row;
        format_menu.maps[row]=(u32)format_menu.events[row];
        copy(format_menu.events[row],events,ROTATION_EVENTS*sizeof(format_menu.events[row][0]));
        u32 destination=row==2 ? 0x431u : 0x430u;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=format_menu.events[row][i];
            if (entry[0]==0x257 || entry[0]==0x25c || entry[0]==0x27d) {
                entry[1]=(u32)actions[row];
                entry[2]=0;
                entry[3]=destination;
            } else if (entry[0]==0x252 || entry[0]==0x27f) {
                entry[1]=entry[2]=0;
                entry[3]=0x430u;
            }
        }
        z72_f2_add_right(format_menu.events[row],ROTATION_EVENTS,(u32)actions[row],destination);
    }
    return (struct z72_menu_page){format_menu.header,format_menu.callbacks};
}

void screenshots_notice(enum shot_result result)
{
    u32 time=CALL(0x1062e59du,u32,void)();
    __atomic_store_n(&notice_posted,time,__ATOMIC_RELAXED);
    __atomic_store_n(&notice_pending,result,__ATOMIC_RELEASE);
}

static void update(void)
{
    screenshots_update();
    u32 pending=__atomic_load_n(&notice_pending,__ATOMIC_ACQUIRE);
    if (!notice_label && !pending) return;
    u32 time=CALL(0x1062e59du,u32,void)();
    u32 visible=CALL(0x10712c25u,u32,void)();
    if (notice_label) {
        int own=visible && CALL(0x1071259fu,u32,void)()==notice_label;
        if (own && time-notice_started<1500 && screenshots_enabled()) return;
        if (own) {
            CALL(0x107125a5u,void,void)();
            return;
        }
        notice_label=0;
    }
    if (!pending) return;
    u32 expected=pending;
    if (!screenshots_enabled() || (int)(time-__atomic_load_n(&notice_posted,__ATOMIC_RELAXED))>5000) {
        __atomic_compare_exchange_n(&notice_pending,&expected,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        return;
    }
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if (!screenshots_can_write(0) || !first_label || visible ||
        (menu>=1 && menu<=3) || (playback>=1 && playback<=3) || CALL(0x106355a1u,u32,void)()) return;
    pending=__atomic_exchange_n(&notice_pending,0,__ATOMIC_ACQ_REL);
    if (!pending) return;
    static u32 panel[8];
    notice_label=first_label+pending;
    notice_started=time;
    for (u32 i=0;i<8;++i) panel[i]=WORD(0x1094104cu+4*i);
    panel[0]=notice_label;
    CALL(0x10711badu,void,u32,u32,const void *,u32,u32)(1,notice_label,panel,1,0);
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const texts[3][LABEL_COUNT]={
        {[TITLE]=u"Screen capture",[SAVED]=u"Screenshot saved",[NO_FRAME]=u"No live view frame",
         [FAILED]=u"Screenshot failed",[JPEG_UNCONFIRMED]=u"JPEG not confirmed",[BMP_FAILED]=u"BMP save failed"},
        {[TITLE]=u"屏幕截图",[SAVED]=u"截图已保存",[NO_FRAME]=u"未取得取景画面",
         [FAILED]=u"截图失败",[JPEG_UNCONFIRMED]=u"JPEG 未确认",[BMP_FAILED]=u"BMP 保存失败"},
        {[TITLE]=u"螢幕截圖",[SAVED]=u"截圖已儲存",[NO_FRAME]=u"未取得取景畫面",
         [FAILED]=u"截圖失敗",[JPEG_UNCONFIRMED]=u"JPEG 未確認",[BMP_FAILED]=u"BMP 儲存失敗"}
    };
    return texts[language][offset];
}

static const unsigned short *format_label(u32 language,u32 offset)
{
    static const unsigned short *const save_labels[]={u"Save",u"保存",u"儲存"};
    static const unsigned short *const choices[]={u"JPEG",u"BMP"};
    if (offset==FORMAT_TITLE) return label(language,TITLE);
    return offset==FORMAT_SAVE ? save_labels[language] : choices[offset-FORMAT_JPEG];
}

static const struct z72_feature_setup setup={
    .group=Z72_SETUP_GROUP,.label_count=FORMAT_LABEL_COUNT,.label=format_label,
    .open=format_open,.value=format_status,.bind_page=bind_formats,.value_text_slot=format_status_text,
    .help_text={
        u"Save an image of the camera screen\nto the card. Choose the file format\nand assign a button under f2 Custom\ncontrols.",
        u"将相机屏幕保存到存储卡。选好文\n件格式后，可在 f2 自定义控制里\n分配截图按键。",
        u"將相機螢幕儲存到記憶卡。選好檔\n案格式後，可在 f2 自訂控制中指\n定螢幕截圖按鍵。",
    }
};

static void bind(u32 first,u32 icon_first) { (void)icon_first;first_label=first;action.title=first+TITLE; }
static const struct z72_menu_resources resources={.labels=LABEL_COUNT,.label=label,.bind=bind};
static const struct z72_diagnostics_source diagnostics={"screenshots",screenshots_collect};
static const struct z72_photo_capture_events photo_events={.defer_image=screenshots_defer_image};

__attribute__((visibility("hidden"))) const struct z72_feature z72_screenshots={
    .load_settings=restore,.install_hooks=screenshots_update,
    .observe_raw_input=screenshots_input,.observe_display_frame=screenshots_frame,
    .after_live=update,.after_live_idle=update,.f2=&action,.resources=&resources,
    .diagnostics=&diagnostics,.photo_events=&photo_events,.setup=&setup
};
