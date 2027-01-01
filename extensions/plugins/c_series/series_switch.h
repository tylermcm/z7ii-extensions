/* SPDX-License-Identifier: MIT */
#include "extension_settings.h"
#include "modules.h"

enum { SERIES_ENABLE_ID=0x38d0u };
static int series_valid(u32 value) { return value<=1; }
static struct extension_settings_file series_config=Z72_EXTENSION_SETTINGS("CSERIES",0x31525343u,series_valid);
static const struct z72_feature_setup series_menu;
static struct setup_switch_menu series_choice;
static z72_open_setup_choice series_open;

static u32 series_status(void) { return LOAD(series_on) ? 0xd2u : 0xd1u; }

static void load_series(void)
{
    STORE(series_on,z72_feature_active(open_gate) && extension_settings_select(&series_config)==1);
}

static void install(void)
{
    if (LOAD(series_on) && !install_capture()) {
        STORE(series_on,0);
        z72_photo_menu_refresh_status(&series_menu);
    }
}

static u32 save_series(u32 value)
{
    if (value==LOAD(series_on)) return 0;
    if (LOAD(held) || LOAD(request) || z72_photo_powering_off() ||
        !transition(IDLE,PENDING)) return 1;
    int ok=!value || (z72_feature_active(open_gate) && install_capture());
    /* Release the temporary silent setting before disabling the picker.
     * If the card write fails, keep the current C selection intact. */
    int undo_silent=!value && restore_silent && z72_photo_property(Z72_PHOTO_SILENT)==1;
    if (undo_silent) ok=z72_photo_set_property(Z72_PHOTO_SILENT,0);
    if (ok && !extension_settings_save(&series_config,value)) {
        if (undo_silent) z72_photo_set_property(Z72_PHOTO_SILENT,1);
        ok=0;
    }
    if (ok) {
        if (!value) {
            restore_silent=0;
            STORE(enabled,0);
            leave_mode();
        }
        STORE(series_on,value);
        z72_photo_menu_refresh_status(&series_menu);
        z72_photo_menu_refresh_status(&photo_entry);
    }
    STORE(state,IDLE);
    return !ok;
}

static void series_init(const u32 *page)
{
    setup_switch_page_init(page,series_choice.title[0],SERIES_ENABLE_ID+!LOAD(series_on));
}

static u32 open_series(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return series_open(series_choice.header,series_choice.callbacks);
}

static u32 series_enable(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save_series(1); }
static u32 series_disable(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save_series(0); }
static const struct setup_switch_menu *prepare_series(u32 text,u32 *cell,u32 row,z72_open_setup_choice open)
{
    (void)cell;(void)row;
    const z72_menu_callback actions[]={series_enable,series_disable};
    setup_switch_prepare(&series_choice,SERIES_ENABLE_ID,actions,series_init);
    series_choice.title[0]=text;
    series_choice.title[1]=1;
    series_open=open;
    return &series_choice;
}

static const unsigned short *series_help(u32 lang,u32 offset)
{
    (void)offset;
    if (lang==1) return u"在释放模式中加入 C30、C60、C120。\n选择 C 档后使用静音拍摄和视频取景。\n按住快门拍摄，松开后保存 JPEG。\n请保持 Open Gate 功能开关开启。";
    if (lang==2) return u"在快門釋放模式中加入 C30、C60、C120。\n選擇 C 檔後使用靜音攝影和短片實時顯示。\n按住快門拍攝，放開後儲存 JPEG。\n請保持 Open Gate 功能開關開啟。";
    return u"Add C30, C60 and C120 to release mode.\nC modes use silent photography and\nmovie live view. Release to save JPEGs.\nKeep the Open Gate module enabled.";
}

static const struct z72_feature_setup series_menu={
    .group=Z72_PHOTO_GROUP,.labels={u"C-series bursts",u"C 连拍",u"C 連拍"},
    .open=open_series,.value=series_status,.prepare=prepare_series,
    .label_count=2,.label=series_help,.help=1
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_c_series_switch={
    .setup=&series_menu,.load_settings=load_series
};
