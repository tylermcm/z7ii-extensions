/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "movie_options.h"
#include "raw.h"
#include "menu_font.h"
#include "menu_fallback_glyphs.h"
#include "status_icons.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum {
    TEXT_RAW=0, TEXT_TARGET, TEXT_DUAL, TEXT_MOV_TARGET,
    TEXT_ON, TEXT_OFF, TEXT_SD, TEXT_CF, TEXT_FOLLOW,
    TEXT_SPLIT,TEXT_SINGLE,TEXT_4G,TEXT_8G,TEXT_16G,TEXT_32G,
    TEXT_TIMEOUT,TEXT_BLACK,TEXT_PREVIOUS,TEXT_STOP,
    TEXT_COMPRESSION,TEXT_MIXED,TEXT_ALL,TEXT_DISABLED,
    TEXT_MOV_SYNC,
    TEXT_END,
};
enum { ENABLE,RAW_CARD,DUAL,MOV_CARD,SPLIT,TIMEOUT,COMPRESSION,SYNC,FIELD_COUNT };
static const struct z72_movie_option fields[FIELD_COUNT]={
    {TEXT_RAW,2,{TEXT_ON,TEXT_OFF}},
    {TEXT_TARGET,2,{TEXT_SD,TEXT_CF}},
    {TEXT_DUAL,2,{TEXT_ON,TEXT_OFF}},
    {TEXT_MOV_TARGET,3,{TEXT_SD,TEXT_CF,TEXT_FOLLOW}},
    {TEXT_SPLIT,5,{TEXT_SINGLE,TEXT_4G,TEXT_8G,TEXT_16G,TEXT_32G}},
    {TEXT_TIMEOUT,3,{TEXT_BLACK,TEXT_PREVIOUS,TEXT_STOP}},
    {TEXT_COMPRESSION,3,{TEXT_MIXED,TEXT_ALL,TEXT_DISABLED}},
    {TEXT_MOV_SYNC,2,{TEXT_ON,TEXT_OFF}}
};

static const unsigned short *menu_label(u32 language,u32 label)
{
    static const unsigned short *const names[3][TEXT_END-TEXT_RAW]={
        {u"RAW video recording",u"RAW destination",u"Record normal video too",u"Normal video destination",
         u"ON",u"OFF",u"SD card",u"CFexpress/XQD",u"Use camera setting",
         u"RAW video file splitting",u"No splitting",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB",
         u"Timeout handling",u"Black frame",u"Repeat previous frame",u"Stop recording",
         u"Lossless compression",u"Mixed",u"All frames",u"Off",
         u"MOV black frame sync"
        },
        {u"RAW 视频录制",u"RAW 目标位置",u"同时录制普通视频",u"普通视频目标位置",
         u"ON",u"OFF",u"SD 卡",u"CFexpress/XQD",u"跟随原厂设置",
         u"RAW 视频文件分段",u"不分段",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB",
         u"超时设置",u"黑帧",u"复制上一帧",u"停止录制",
         u"无损压缩",u"混合",u"全部",u"关闭",
         u"MOV 黑帧同步"
        },
        {u"RAW 影片錄製",u"RAW 目標位置",u"同時錄製普通影片",u"普通影片目標位置",
         u"ON",u"OFF",u"SD 卡",u"CFexpress/XQD",u"跟隨原廠設定",
         u"RAW 影片檔案分段",u"不分段",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB",
         u"逾時設定",u"黑畫格",u"複製上一格",u"停止錄製",
         u"無損壓縮",u"混合",u"全部",u"關閉",
         u"MOV 黑畫格同步"
        }
    };
    return names[language][label];
}

static const unsigned char shift[FIELD_COUNT]={0,2,4,6,8,16,24,26};
static const unsigned char mask[FIELD_COUNT]={1,1,1,3,7,3,3,1};

static u32 selection(u32 field)
{
    return (raw_options()>>shift[field])&mask[field];
}

static int save(u32 field,u32 row)
{
    const u32 value=(raw_options()&~((u32)mask[field]<<shift[field]))|(row<<shift[field]);
    return raw_apply_options(value,1);
}

static u32 status(u32 field)
{
    u32 value=selection(field);
    if (field==ENABLE || field==DUAL || field==SYNC) return value ? 0xd1u : 0xd2u;
    if (field==RAW_CARD || field==MOV_CARD) {
        if (value==2u) value=CALL(0x1063c7d5u,u32,u32)(0xc3a)!=1u;
        return value ? 0x1550u : 0xe52u;
    }
    return 0xd7u;
}

static const struct z72_movie_options options={fields,FIELD_COUNT,selection,status,save};

static u32 open_raw(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return z72_movie_options_open(&options);
}

static u32 parent_value(void) { return status(ENABLE); }

/* Both Chinese translations of these rows use the supplemental C 1.70 face. */
static const unsigned short fallback_labels[]={TEXT_FOLLOW,TEXT_TIMEOUT,TEXT_MIXED};
static const struct z72_menu_font raw_menu_font={
    z72_fallback_glyphs,sizeof(z72_fallback_glyphs)/sizeof(*z72_fallback_glyphs),
    fallback_labels,sizeof(fallback_labels)/sizeof(*fallback_labels)
};

static const struct z72_feature_setup menu={
    .menu_font=&raw_menu_font,
    .group=Z72_MOVIE_GROUP,
    .label_count=TEXT_END,
    .label=menu_label,
    .options=&options,
    .open=open_raw,
    .value=parent_value,
    .help_text={
        u"Record a ZRV file, with optional\nstandard video. Exit the 1372P Open\nGate frame size before enabling RAW.",
        u"录制 ZRV，可同时录制普通视频。\n开启 RAW 前，请先退出 1372P\nOpen Gate 画面尺寸。",
        u"錄製 ZRV，可同時錄製一般短片。\n啟用 RAW 前，請先退出 1372P\nOpen Gate 畫面大小。",
    }
};

enum { RAW_STANDBY_ICON, RAW_RECORDING_ICON };
static u32 status_icon_base;

static void bind_status_icons(u32 first_label,u32 first_icon)
{
    (void)first_label;
    status_icon_base=first_icon;
}

static u32 status_icon(void)
{
    return raw_enabled() && raw_irq_installed() ? status_icon_base+(raw_recording() ? RAW_RECORDING_ICON : RAW_STANDBY_ICON) : 0;
}

static const struct z72_icon_resource status_images[]={
    [RAW_STANDBY_ICON]={0,sizeof(status_standby),{0,0},status_standby},
    [RAW_RECORDING_ICON]={0,sizeof(status_recording),{0,0},status_recording},
};
static const struct z72_menu_resources status_resources={
    .icons=sizeof(status_images)/sizeof(*status_images),.images=status_images,.bind=bind_status_icons
};

extern const struct z72_diagnostics_source z72_movie_raw_diagnostics;

__attribute__((visibility("hidden"))) const struct z72_feature z72_movie_raw={
    .settings_profiles=raw_settings_profiles,
    .owns_movie_capture=raw_enabled,
    .movie_ui=raw_movie_ui,
    .update_live=raw_update_live,
    .diagnostics=&z72_movie_raw_diagnostics,
    .setup=&menu,
    .resources=&status_resources,
    .movie_status_icon=status_icon,
};
