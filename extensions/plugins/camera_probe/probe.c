/* SPDX-License-Identifier: MIT */
/* Test builds only. Records what two planned features need to know about the
 * camera and adds it to Setup Menu > Export log. It changes no setting.
 *
 * 1. Does the camera orientation update with the viewfinder and while focusing?
 * 2. Which property holds the exposure compensation? Export one log at +1.0
 *    and one at -0.7, then compare the p1f0-p228 lines. Do this after
 *    switching on, before the first RAW photo.
 * 3. How is a RAW file laid out in memory before it is written? raw_files.c
 * 4. How does the camera enlarge a picture on its displays? zoom_log.c
 * 5. How much of its shared memory is free? A crash record of an older
 *    version shows a native request that failed because there was none left. */
#include "diagnostics.h"
#include "display_state.h"
#include "features.h"
#include "photo_capture_hooks.h"
#include "raw_files.h"
#include "zoom_log.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define HALF(a) (*(const volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { LCD_IDLE, LCD_AF, EVF_IDLE, EVF_AF, PICTURE, SITUATIONS, TURNS=16,
       HORIZON=0xb1821664u, FIRST_PROPERTY=0x1f0, PROPERTIES=64, PER_LINE=8 };

static struct { u32 passes,poses,turns,tilts,longest_gap; } seen[SITUATIONS];
static struct { u32 when,what; } turns[TURNS];
static u32 turn_count,last_pose=~0u,last_tilt,last_pass,ran;
/* The two memory areas that native code and the extensions share. */
static struct { u32 id,result,free,largest,least_free,least_largest,when; } memory[2];

static void sample_memory(u32 now)
{
    for (u32 i=0;i<2;++i) {
        u32 info[4]={0,0,0,0};
        memory[i].id=WORD(0xb1f7cbacu+20u*i);
        if ((int)memory[i].id<=0) continue;
        memory[i].result=CALL(0x10104788u,u32,u32,u32 *)(memory[i].id,info);
        if (memory[i].result) continue;
        memory[i].free=info[2];
        memory[i].largest=info[3];
        if (!memory[i].when || info[2]<memory[i].least_free) {
            memory[i].least_free=info[2];
            memory[i].when=now;
        }
        if (!memory[i].least_largest || info[3]<memory[i].least_largest) memory[i].least_largest=info[3];
    }
}

/* GUI task: the live pass and the idle pass. */
static void sample(void)
{
    const u32 now=CALL(0x1062e59du,u32,void)();
    const u32 pose=CALL(0x103d4097u,u32,void)(),tilt=HALF(HORIZON+0x20)|((u32)BYTE(HORIZON+0x26)<<16);
    const unsigned playback=BYTE(0xb1828174u);
    const int focusing=WORD(0xb18698e4u) || WORD(0xb18698f4u) || BYTE(0xb23f6a80u)==4;
    u32 now_in=(WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==Z72_EVF_OUTPUT ? EVF_IDLE : LCD_IDLE;
    if (focusing) ++now_in;
    if (WORD(0xb181dabcu) || (playback>=1 && playback<=3)) now_in=PICTURE;
    ++seen[now_in].passes;
    seen[now_in].poses|=1u<<(pose<31u ? pose : 31u);
    if (tilt!=last_tilt) ++seen[now_in].tilts;
    if (ran && now-last_pass>seen[now_in].longest_gap) seen[now_in].longest_gap=now-last_pass;
    if (pose!=last_pose) {
        ++seen[now_in].turns;
        turns[turn_count%TURNS].when=now;
        turns[turn_count%TURNS].what=(now_in<<8)|(pose&255u);
        ++turn_count;
    }
    last_pose=pose;
    last_tilt=tilt;
    last_pass=now;
    ran=1;
    static u32 asked;
    if (!asked || now-asked>=200u) {
        asked=now ? now : 1u;
        sample_memory(now);
    }
    probe_zoom_live();
}

static char *hex(char *out,u32 value,u32 digits)
{
    for (u32 i=digits;i;--i) *out++="0123456789abcdef"[(value>>(4*(i-1)))&15u];
    return out;
}

static void collect(struct z72_diagnostic_log *log)
{
    static const char *const names[SITUATIONS]={"screen","screen_focusing","viewfinder","viewfinder_focusing","picture"};
    char line[PER_LINE*9+1];
    z72_diagnostics_text(log,"columns","passes poses turns tilts longest_gap_ms (hex)");
    for (u32 i=0;i<SITUATIONS;++i) {
        const u32 values[]={seen[i].passes,seen[i].poses,seen[i].turns,seen[i].tilts,seen[i].longest_gap};
        char *out=line;
        for (u32 j=0;j<5;++j) {
            out=hex(out,values[j],8);
            *out++=j<4 ? ' ' : 0;
        }
        z72_diagnostics_text(log,names[i],line);
    }
    for (u32 i=turn_count>TURNS ? turn_count-TURNS : 0;i<turn_count;++i) {
        char *out=hex(line,turns[i%TURNS].when,8);
        *out++=' ';
        out=hex(out,turns[i%TURNS].what,4);
        *out=0;
        z72_diagnostics_text(log,"turn",line);
    }
    z72_diagnostics_text(log,"memory_columns","id result free largest least_free least_largest when_ms (hex)");
    for (u32 i=0;i<2;++i) {
        char *out=line;
        for (u32 j=0;j<7;++j) {
            out=hex(out,(&memory[i].id)[j],8);
            *out++=j<6 ? ' ' : 0;
        }
        z72_diagnostics_text(log,"memory",line);
    }
    probe_raw_collect(log);
    probe_zoom_collect(log);

    /* Nothing has asked the camera for all of these properties before. The RAW
     * notes are only in memory, so never risk them for this. */
    if (probe_raw_files()) {
        z72_diagnostics_text(log,"properties","skipped after RAW files, restart the camera first");
        return;
    }
    /* Read through the camera's own property getter. */
    for (u32 row=0;row<PROPERTIES;row+=PER_LINE) {
        char key[]="p000",*out=line;
        hex(key+1,FIRST_PROPERTY+row,3);
        for (u32 i=0;i<PER_LINE;++i) {
            out=hex(out,CALL(0x1063c7d5u,u32,u32)(FIRST_PROPERTY+row+i),8);
            *out++=i<PER_LINE-1 ? ' ' : 0;
        }
        z72_diagnostics_text(log,key,line);
    }
}

static const struct z72_photo_capture_events photo_events={
    .notices={
        [Z72_PHOTO_FILE_NOTICE]={.before=probe_raw_local},
        [Z72_PHOTO_IMAGE_NOTICE]={.before=probe_raw_closed}
    }
};
static const struct z72_diagnostics_source diagnostics={"camera_probe",collect};
__attribute__((visibility("hidden"))) const struct z72_feature z72_camera_probe={
    .update_live=sample,.before_live_idle=sample,.diagnostics=&diagnostics,
    .observe_display_frame=probe_zoom_frame,
    .before_display_packet=probe_zoom_before,.after_secondary_packet=probe_zoom_after,.before_card_peer=probe_raw_peer,.photo_events=&photo_events
};
