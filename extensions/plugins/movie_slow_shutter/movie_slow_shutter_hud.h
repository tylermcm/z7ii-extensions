/* SPDX-License-Identifier: MIT */
/* C 1.70 live-view shutter widget and its display snapshot index. */
enum {
    SHUTTER_WIDGET=10u, SHUTTER_PARTS=9u, SHUTTER_CONTROL=0xb181e2ccu, SHUTTER_DESCRIPTOR=0xb181e47cu,
    SHUTTER_DRAW=0x105240b3u, SHUTTER_DISPLAY_TV=0xb202be8cu,
    SHUTTER_OSD_1=28u, SHUTTER_OSD_1_3=29u, SHUTTER_OSD_1_6=31u, SHUTTER_OSD_30=44u
};

static int shutter_hud_ready(void)
{
    return WORD(0x1094aa24u+4u*SHUTTER_WIDGET)==SHUTTER_DESCRIPTOR &&
        WORD(0x10949b30u+4u*SHUTTER_WIDGET)==SHUTTER_DRAW &&
        WORD(SHUTTER_DESCRIPTOR+0x2cu)==SHUTTER_CONTROL && BYTE(SHUTTER_DESCRIPTOR+0x28u)==SHUTTER_PARTS;
}

static u32 shutter_hud_recording_tv(const struct movie_rate *rate,u32 tv,int rec)
{
    enum { WAITING, CHECKING, CONFIRMED };
    static u32 selected=NO_SLOW_TV,matched_at;
    static int state;
    /* A confirmed slow exposure can span the codec warm-up. Keep
     * checking the sensor until the recording worker takes ownership. */
    if (rec && tv!=NO_SLOW_TV && rate==clip_rate && vfr_active() && vfr.preview_start &&
        !__atomic_load_n(&output.failed,__ATOMIC_ACQUIRE) &&
        __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)==IDLE &&
        __atomic_load_n(&output.enabled,__ATOMIC_ACQUIRE) && sensor_shutter_matches(rate,tv)) {
        selected=tv;
        state=CONFIRMED;
        return tv;
    }
    if (!rec || tv==NO_SLOW_TV || __atomic_load_n(&timing.phase,__ATOMIC_ACQUIRE)!=APPLY ||
        rate!=clip_rate || !__atomic_load_n(&timing.slow_started,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&timing.slow_status,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&output.failed,__ATOMIC_ACQUIRE)) {
        selected=NO_SLOW_TV;
        state=WAITING;
        return rec ? NO_SLOW_TV : tv;
    }
    if (tv!=selected) {
        selected=tv;
        state=WAITING;
    }
    if (state==CONFIRMED) return tv;
    if (!sensor_shutter_matches(rate,tv)) {
        state=WAITING;
        return NO_SLOW_TV;
    }
    const u32 now=tick();
    if (state==WAITING) {
        matched_at=now;
        state=CHECKING;
    }
    /* Once confirmed, keep the current label until the dial changes or the
     * recorder gives up slow timing. An intermediate readback can be stock. */
    if (now-matched_at<250u) return NO_SLOW_TV;
    state=CONFIRMED;
    return tv;
}

static void update_shutter_snapshot(void)
{
    if (powering_off()) return;
    const struct movie_rate *rate=__atomic_load_n(&range_rate,__ATOMIC_ACQUIRE);
    const u32 selected=rate && __atomic_load_n(&enabled,__ATOMIC_ACQUIRE) && manual_movie() ?
        supported_shutter(rate) : NO_SLOW_TV;
    const int rec=BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE);
    const u32 tv=shutter_hud_recording_tv(rate,selected,rec);
    if (tv==NO_SLOW_TV) return;

    const u32 menu=BYTE(0xb1824f0cu), playback=BYTE(0xb1828174u);
    const u32 output=WORD(0xb181d3a4u)&7u, scene=BYTE(0xb181da91u);
    if (!((output==1u && !scene) || (output==4u && scene==2u)) || BYTE(0xb1821b18u) ||
        WORD(0xb202f728u)!=0xb1821b1cu || WORD(0xb181dabcu) ||
        (menu>=1u && menu<=3u) || (playback>=1u && playback<=3u)) return;

    const u32 original=WORD(SHUTTER_DISPLAY_TV);
    if (original<SHUTTER_OSD_1 || original>SHUTTER_OSD_30) return;
    WORD(SHUTTER_DISPLAY_TV)=tv==TV_1 ? SHUTTER_OSD_1 : tv==TV_1_3 ? SHUTTER_OSD_1_3 :
        SHUTTER_OSD_1_6+(tv-TV_1_6)/8u;
}

static u32 shutter_snapshot(void)
{
    /* 105525CA has copied the native index into the GUI snapshot. Publish
     * the selected index before the native layout, comparison and drawing. */
    update_shutter_snapshot();
    return CALL(0x10620b7du,u32,void)();
}

static int install_shutter_hud(void)
{
    static const struct z72_inline_site site={
        .site=0x10552c94u,.original=0xff72f0cdu,.continuation=0xe068e000u,.island=0x100ffff8u
    };
    static int installed;
    if (!installed) installed=z72_inline_call_install(&site,(u32)shutter_snapshot)==Z72_INLINE_READY;
    return installed;
}
