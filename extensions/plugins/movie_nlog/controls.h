/* SPDX-License-Identifier: MIT */
#include "status_icons.h"

static u32 icon_base,claimed_key;
enum { NLOG_ENABLE,NLOG_SPLIT };
enum { TITLE,RECORDING,SPLITTING,ON_LABEL,OFF_LABEL,SINGLE,GB4,GB8,GB16,GB32,LABEL_COUNT };
static const struct z72_movie_option fields[]={
    {RECORDING,2,{ON_LABEL,OFF_LABEL}},
    {SPLITTING,5,{SINGLE,GB4,GB8,GB16,GB32}},
};
static const unsigned short *menu_label(u32 language,u32 label)
{
    static const unsigned short *const names[3][LABEL_COUNT]={
        {u"1080P25P Internal N-Log",u"N-Log recording",u"File splitting (GiB)",u"ON",u"OFF",
         u"No splitting",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB"},
        {u"1080P25P N-Log 内录",u"N-Log 视频录制",u"文件分段 (GiB)",u"ON",u"OFF",
         u"不分段",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB"},
        {u"1080P25P N-Log 內錄",u"N-Log 影片錄製",u"檔案分段 (GiB)",u"ON",u"OFF",
         u"不分段",u"4 GiB",u"8 GiB",u"16 GiB",u"32 GiB"},
    };
    return names[language][label];
}

static int valid_choice(u32 value) { return (value>>1)<fields[NLOG_SPLIT].count; }
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("NLOG",0x31474c4eu,valid_choice);

static int enabled(void) { return load(&nlog_done_enabled)!=0; }

static int enable_capture(void)
{
    /* N-Log and RAW own the same exclusive encoder / capture resource. */
    if (encoder_pending || !z72_movie_mode_claim(Z72_MOVIE_NLOG)) return 0;
    if (z72_raw_input_install()!=Z72_INLINE_READY) goto failed;
    if (!start_worker(&producer,capture_worker,1u)) goto failed;
    if (!start_worker(&writer,card_worker,2u)) goto failed;
    if (!install()) goto failed;
    updates=previous=stable=0;
    publish(&table_match,0);
    publish(&wait_count,0);
    publish(&failed,0);
    publish(&stage,WARM);
    publish(&nlog_done_enabled,1);
    return 1;
failed:
    z72_movie_mode_release(Z72_MOVIE_NLOG);
    return 0;
}

static int disable_capture(void)
{
    if (encoder_pending || !uninstall()) return 0;
    publish(&stage,IDLE);
    z72_movie_mode_release(Z72_MOVIE_NLOG);
    return 1;
}

static void load_choice(void)
{
    const int saved=extension_settings_select(&settings);
    if (saved<0) return;
    publish(&split_choice,(u32)saved>>1);
    if (saved&1) enable_capture();
}

static u32 selection(u32 field)
{
    return field==NLOG_ENABLE ? !enabled() : load(&split_choice);
}

static int save_choice(u32 field,u32 row)
{
    if (field>NLOG_SPLIT || row>=fields[field].count) return 0;
    const int on=field==NLOG_ENABLE ? !row : enabled();
    const u32 split=field==NLOG_SPLIT ? row : load(&split_choice);
    const int toggle=on!=enabled();
    if (load(&session)!=OFF || WORD(GRAPH+4u) || BYTE(0xb1811788u) || BYTE(0xb181176cu)) {
        return 0;
    }
    if (toggle && !(on ? enable_capture() : disable_capture())) return 0;
    if (!extension_settings_save(&settings,(split<<1)|(u32)on)) {
        if (toggle) {
            if (on) disable_capture();
            else enable_capture();
        }
        return 0;
    }
    publish(&split_choice,split);
    return 1;
}

/* Consume the physical REC edge before C 1.70 can switch graph 6 to
 * native MOV capture. Retain the key through release, including a hold. */
static void input(u32 packet)
{
    enum { REC=4 };
    const int down=z72_f2_held(packet,REC);
    const int press=z72_f2_pressed(packet,REC);
    if (!claimed_key) {
        if (!press || !enabled()) return;
        if (WORD(0xb25519b8u)!=1u || BYTE(0xb1811788u) ||
            BYTE(0xb181176cu) || WORD(0xb202f728u)!=0xb1821b1cu ||
            (BYTE(0xb1824f0cu)>=1u && BYTE(0xb1824f0cu)<=3u) ||
            (BYTE(0xb1828174u)>=1u && BYTE(0xb1828174u)<=3u)) return;
        const u32 state=load(&session);
        if (state==OPENING || state==RUNNING) stop_stream(USER);
        else if (state==OFF && load(&stage)==WARM && load(&range_active) && bound() &&
                 !encoder_pending && !WORD(0xb26b38c8u)) {
            publish(&failed,0);
            publish(&stop_reason,0);
            publish(&session,OPENING);
        }
    }
    claimed_key=down;
    z72_f2_clear_key((u32 *)packet,REC);
}

static u32 value(void) { return enabled() ? Z72_VALUE_ON : Z72_VALUE_OFF; }

static u32 option_status(u32 field)
{
    if (field==NLOG_ENABLE) return value();
    const u32 split=load(&split_choice);
    if (!split) return Z72_VALUE_OFF;
    if (split<3u) return z72_value_digit(2u<<split);
    if (split==3u) return Z72_VALUE_16;
    const u32 image=z72_value_picture_id(Z72_PICTURE_32);
    return image ? image : Z72_VALUE_NONE;
}
static const struct z72_movie_options options={fields,2,selection,option_status,save_choice};

static u32 open_choice(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return z72_movie_options_open(&options);
}

static void bind_icons(u32 label,u32 icon) { (void)label; icon_base=icon; }

static u32 icon(void)
{
    if (!enabled()) return 0;
    const u32 state=load(&session);
    if (recording_live()) return icon_base+1u;
    if (state!=OFF || load(&failed) || (load(&range_active) && load(&stage)!=WARM))
        return icon_base+2u;
    return load(&range_active) && load(&stage)==WARM && bound() ? icon_base : 0;
}

static const struct z72_icon_resource images[]={
    {0,sizeof(log_white),{0,0},log_white},
    {0,sizeof(log_red),{0,0},log_red},
    {0,sizeof(log_amber),{0,0},log_amber}
};
static const struct z72_menu_resources resources={.icons=3,.images=images,.bind=bind_icons};
static const struct z72_feature_setup menu={
    .group=Z72_MOVIE_GROUP,.label_count=LABEL_COUNT,.label=menu_label,
    .open=open_choice,.value=value,.options=&options,
};
static void collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"enabled",enabled());
    z72_diagnostics_u32(log,"session",load(&session));
    z72_diagnostics_u32(log,"stop",load(&stop_reason));
    z72_diagnostics_u32(log,"frames",load(&consumed));
    z72_diagnostics_u32(log,"io_error",clip.io_error);
}

static const struct z72_diagnostics_source diagnostics={"movie_nlog",collect};

__attribute__((visibility("hidden"))) const struct z72_feature z72_movie_nlog={
    .setup=&menu,.load_settings=load_choice,.observe_raw_input=input,.owns_movie_capture=enabled,
    .movie_status_icon=icon,.resources=&resources,.diagnostics=&diagnostics,
};
