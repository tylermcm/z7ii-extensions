/* SPDX-License-Identifier: MIT */
#include "sound.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "menu_font.h"
#include "glyphs.h"
#include "value_images.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define NATIVE Z72_SWITCH_CALL
enum {
    TEXT_TITLE,TEXT_FILE,TEXT_BURST,TEXT_VOLUME,TEXT_PREVIEW,
    TEXT_WAV1,TEXT_DISABLE=TEXT_WAV1+SOUND_CLIP_COUNT,
    TEXT_FIRST,TEXT_LEVEL1=TEXT_FIRST+SOUND_BURST_MODE_COUNT,
    TEXT_MISSING1=TEXT_LEVEL1+SOUND_VOLUME_MAX,TEXT_COUNT=TEXT_MISSING1+SOUND_CLIP_COUNT
};

enum { SOUND_ROW_ID=0x2ec0u,
       ROOT_VIEW=0, FILE_VIEW, BURST_VIEW, VOLUME_VIEW, VIEW_COUNT,
       SOUND_MENU_ROWS=SOUND_CLIP_COUNT+1, VALUE_ACTION=0xd7u };

static struct {
    z72_u32 header[6],title[24],rows[SOUND_MENU_ROWS][7],maps[SOUND_MENU_ROWS];
    z72_u32 events[SOUND_MENU_ROWS][ROTATION_EVENTS][4];
} sound_views[VIEW_COUNT];
static z72_u32 sound_view,sound_root_row,sound_root_layout[4],sound_callbacks[5],sound_first_label;
static z72_open_setup_choice open_choice;

static u32 status(void) { return sound_setting(SOUND_FILE) ? 0xd2u : 0xd1u; }

static void refresh_volume_status(void)
{
    /* Nikon's own digit picture, as on its numbered settings. */
    u32 digit=z72_value_digit(sound_setting(SOUND_VOLUME));
    z72_value_image(sound_views[ROOT_VIEW].rows[SOUND_VOLUME],digit ? digit : VALUE_ACTION);
}

static void sound_page_init(const z72_u32 *page)
{
    z72_u32 row=sound_root_row;
    if (sound_view==FILE_VIEW) {
        z72_u32 choice=sound_setting(SOUND_FILE);
        row=choice ? choice-1 : SOUND_CLIP_COUNT;
    } else if (sound_view==BURST_VIEW) row=sound_setting(SOUND_BURST);
    else if (sound_view==VOLUME_VIEW) row=sound_setting(SOUND_VOLUME)-1;
    z72_u32 id=SOUND_ROW_ID+sound_view*8+row;
    if (NATIVE(0x1063bf77u,z72_u32,void)()!=1)
        NATIVE(0x10638983u,void,const z72_u32 *,z72_u32)(page,id);
    NATIVE(0x1063ac0du,void,const z72_u32 *,z72_u32,z72_u32)(page,id,1);
}

static z72_u32 sound_show(z72_u32 view)
{
    u32 previous=sound_view;
    if (view==ROOT_VIEW) refresh_volume_status();
    if (view==FILE_VIEW) {
        for (u32 row=0;row<SOUND_CLIP_COUNT;++row)
            sound_views[FILE_VIEW].rows[row][0]=sound_first_label+row+
                (sound_unavailable(row+1) ? TEXT_MISSING1 : TEXT_WAV1);
    }
    sound_view=view;
    u32 result=z72_setup_menu_show_child(sound_views[previous].header,sound_views[view].header,sound_callbacks);
    if (result) sound_view=previous;
    return result;
}

static z72_u32 open_sound_menu(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    sound_root_row=sound_view=ROOT_VIEW;
    refresh_volume_status();
    return open_choice(sound_views[ROOT_VIEW].header,sound_callbacks);
}

static z72_u32 sound_back(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return sound_show(ROOT_VIEW);
}

static z72_u32 sound_pick(z72_u32 row)
{
    if (sound_view==ROOT_VIEW) {
        if (row==3) { sound_preview(); return 0; }
        sound_root_row=row;
        return sound_show(FILE_VIEW+row);
    }
    if (sound_view==FILE_VIEW) {
        u32 clip=row==SOUND_CLIP_COUNT ? 0 : row+1;
        if (!sound_save(SOUND_FILE,clip))
            return sound_unavailable(clip) ? sound_show(FILE_VIEW) : 1;
        sound_views[ROOT_VIEW].rows[0][5]=status();
        z72_photo_menu_refresh_status(&sound_menu);
    } else if (sound_view==BURST_VIEW) {
        if (!sound_save(SOUND_BURST,row)) return 1;
    } else if (sound_view==VOLUME_VIEW) {
        if (!sound_save(SOUND_VOLUME,row+1)) return 1;
    }
    return sound_show(ROOT_VIEW);
}

#define SOUND_PICK(row) \
    static z72_u32 sound_pick##row(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d) \
    { (void)a; (void)b; (void)c; (void)d; return sound_pick(row); }
SOUND_PICK(0)
SOUND_PICK(1)
SOUND_PICK(2)
SOUND_PICK(3)
SOUND_PICK(4)
SOUND_PICK(5)
#undef SOUND_PICK

static struct z72_menu_page bind_page(u32 first,z72_open_setup_choice opener)
{
    const z72_u32 *setup=(const z72_u32 *)Z72_SETUP_MENU;
    const z72_u32 *choice=(const z72_u32 *)0xb18545fcu;
    const z72_u32 *events=(const z72_u32 *)WORD(choice[4]);
    open_choice=opener;
    sound_first_label=first;
    const z72_u32 counts[]={4,SOUND_MENU_ROWS,SOUND_BURST_MODE_COUNT,SOUND_VOLUME_MAX};
    const z72_u32 title_ids[]={TEXT_TITLE,TEXT_FILE,TEXT_BURST,TEXT_VOLUME};
    const z72_u32 label_ids[]={TEXT_FILE,TEXT_WAV1,TEXT_FIRST,TEXT_LEVEL1};
    const z72_u32 layouts[]={(z72_u32)sound_root_layout,0x1187c550u,0x1187c510u,0x1187c540u};
    const z72_menu_callback actions[]={sound_pick0,sound_pick1,sound_pick2,sound_pick3,sound_pick4,sound_pick5};
    sound_root_layout[0]=counts[ROOT_VIEW];
    for (z72_u32 i=1;i<4;++i) sound_root_layout[i]=WORD(setup[1]+i*4);
    for (z72_u32 view=0;view<VIEW_COUNT;++view) {
        z72_u32 *header=sound_views[view].header,*title=sound_views[view].title;
        const z72_u32 *template=view==ROOT_VIEW ? setup : choice;
        for (z72_u32 i=0;i<6;++i) header[i]=template[i];
        header[1]=layouts[view];
        for (z72_u32 i=0;i<24;++i) title[i]=WORD(choice[2]+i*4);
        title[0]=first+title_ids[view];
        title[1]=1;
        header[2]=(z72_u32)title;
        header[3]=(z72_u32)sound_views[view].rows;
        header[4]=(z72_u32)sound_views[view].maps;
        header[5]=(counts[view]<<16)|counts[view];
        for (z72_u32 row=0;row<counts[view];++row) {
            z72_u32 *item=sound_views[view].rows[row];
            for (z72_u32 i=0;i<7;++i) item[i]=WORD(template[3]+i*4);
            item[0]=first+label_ids[view]+row;
            item[1]=item[2]=0xffffu;
            item[3]=0;
            item[4]=view==ROOT_VIEW ? 0x1001u : 0x1000u;
            item[5]=view==ROOT_VIEW ? (row ? VALUE_ACTION : status()) : 0xffffu;
            item[6]=SOUND_ROW_ID+view*8+row;
            for (z72_u32 i=0;i<ROTATION_EVENTS;++i) {
                z72_u32 *map=sound_views[view].events[row][i];
                for (z72_u32 j=0;j<4;++j) map[j]=events[i*4+j];
                if (map[0]==0x257 || map[0]==0x25c || map[0]==0x27d || map[0]==0x252) {
                    map[1]=(z72_u32)actions[row]; map[2]=0; map[3]=0x430;
                }
                if (map[0]==0x256 || map[0]==0x271 || map[0]==0x2cf || map[0]==0x27f) {
                    map[1]=view==ROOT_VIEW ? 0 : (z72_u32)sound_back; map[2]=0;
                    map[3]=view==ROOT_VIEW ? 0x431 : 0x430;
                }
            }
            sound_views[view].maps[row]=(z72_u32)sound_views[view].events[row];
        }
    }

    for (z72_u32 i=1;i<5;++i) sound_callbacks[i]=((const u32 *)0x10969c14u)[i];
    sound_callbacks[0]=(z72_u32)sound_page_init;
    return (struct z72_menu_page){sound_views[ROOT_VIEW].header,sound_callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][TEXT_COUNT]={
        {
            /* Nikon's Camera sounds names: Shutter sound, with Type and Volume. */
            u"Shutter sound",u"Type",u"Continuous release",u"Volume",
            u"Preview current sound",u"SHUTTER1.WAV",u"SHUTTER2.WAV",u"SHUTTER3.WAV",
            u"SHUTTER4.WAV",u"SHUTTER5.WAV",u"Off",u"First shot only",
            u"Every shot",u"Restart on every shot",u"1",u"2",
            u"3",u"4",u"5",u"SHUTTER1.WAV (unavailable)",
            u"SHUTTER2.WAV (unavailable)",u"SHUTTER3.WAV (unavailable)",u"SHUTTER4.WAV (unavailable)",u"SHUTTER5.WAV (unavailable)",
        },
        {
            u"静音拍摄快门声音",u"自定义快门声",u"连拍时播放",u"音量大小",
            u"试听当前音效",u"SHUTTER1.WAV",u"SHUTTER2.WAV",u"SHUTTER3.WAV",
            u"SHUTTER4.WAV",u"SHUTTER5.WAV",u"关闭",u"仅第一张",
            u"每张照片",u"每张从头播放",u"1",u"2",
            u"3",u"4",u"5",u"SHUTTER1.WAV（不可用）",
            u"SHUTTER2.WAV（不可用）",u"SHUTTER3.WAV（不可用）",u"SHUTTER4.WAV（不可用）",u"SHUTTER5.WAV（不可用）",
        },
        {
            u"靜音拍攝快門聲音",u"自訂快門聲",u"連拍時播放",u"音量大小",
            u"試聽目前音效",u"SHUTTER1.WAV",u"SHUTTER2.WAV",u"SHUTTER3.WAV",
            u"SHUTTER4.WAV",u"SHUTTER5.WAV",u"關閉",u"僅第一張",
            u"每張照片",u"每張從頭播放",u"1",u"2",
            u"3",u"4",u"5",u"SHUTTER1.WAV（無法使用）",
            u"SHUTTER2.WAV（無法使用）",u"SHUTTER3.WAV（無法使用）",u"SHUTTER4.WAV（無法使用）",u"SHUTTER5.WAV（無法使用）",
        },
    };
    return labels[language][offset];
}
static const struct z72_menu_glyph glyphs[]={
    {0,207,0x109f3a34u},
    {0x524d,251,0x109e2fe2u+0x32616u}, /* 前 */
    {0x542c,sizeof(sound_u542c),(z72_u32)sound_u542c}, /* 听 */
    {0x5f53,166,0x109e2fe2u+0x1b4e6u}, /* 当 */
    {0x6548,422,0x109e2fe2u+0x3f0d7u}, /* 效 */
    {0x76ee,114,0x10972c2cu+0x1b481u}, /* 目 */
    {0x807d,sizeof(sound_u807d),(z72_u32)sound_u807d}, /* 聽 */
    {0x8a66,436,0x10972c2cu+0x42c38u}, /* 試 */
    {0x8bd5,302,0x109e2fe2u+0x3745bu}, /* 试 */
    {0x97f3,203,0x109e2fe2u+0x42d79u}, /* 音 */
};
static const unsigned short preview_label[]={TEXT_PREVIEW};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),preview_label,1};
const struct z72_feature_setup sound_menu={
    .group=Z72_PHOTO_GROUP,.menu_font=&font,.label_count=TEXT_COUNT,.label=label,
    .open=open_sound_menu,.value=status,.bind_page=bind_page,
    .help_text={
        u"Play a sound when shooting silently.\nChoose a sound, volume, and when\nto repeat it during a burst.",
        u"为静音拍摄播放快门音。可选择音\n效、音量和连拍时的播放方式。",
        u"為靜音攝影播放快門聲。可選擇音\n效、音量和連拍時的播放方式。",
    }
};
