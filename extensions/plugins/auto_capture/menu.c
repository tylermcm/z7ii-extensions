/* SPDX-License-Identifier: MIT */
/* Photo Shooting Menu > Auto capture, after Pixel shift shooting as on the Z 8/Z 9.
 * Same native list pattern as trap focus: a root list and one choice list per row. */
#include "auto_capture.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL
enum {
    TEXT_TITLE,TEXT_SUBJECT,TEXT_MOTION,TEXT_SPEED,TEXT_TARGET,TEXT_SHOTS,TEXT_WAIT,TEXT_FOCUS,
    TEXT_SUBJECT_OFF,TEXT_SUBJECT_1,TEXT_SUBJECT_2,TEXT_SUBJECT_3,TEXT_SUBJECT_4,TEXT_SUBJECT_5,
    TEXT_MOTION_OFF,TEXT_MOTION_ANY,TEXT_MOTION_LEFT,TEXT_MOTION_RIGHT,TEXT_MOTION_UP,TEXT_MOTION_DOWN,
    TEXT_SPEED_1,TEXT_SPEED_2,TEXT_SPEED_3,TEXT_SPEED_4,TEXT_SPEED_5,
    TEXT_TARGET_FULL,TEXT_TARGET_HALF,TEXT_TARGET_THIRD,
    TEXT_SHOTS_1,TEXT_SHOTS_2,TEXT_SHOTS_3,TEXT_SHOTS_4,TEXT_SHOTS_5,TEXT_SHOTS_10,TEXT_SHOTS_20,
    TEXT_WAIT_0,TEXT_WAIT_2,TEXT_WAIT_5,TEXT_WAIT_10,TEXT_WAIT_30,TEXT_WAIT_60,TEXT_WAIT_300,
    TEXT_FOCUS_SKIP,TEXT_FOCUS_FIRE,
    TEXT_END
};
enum { ROOT_VIEW, ENABLE_VIEW, SUBJECT_VIEW, MOTION_VIEW, SPEED_VIEW, TARGET_VIEW, SHOTS_VIEW, WAIT_VIEW, FOCUS_VIEW, AUTO_VIEWS };
enum { AUTO_MENU_ID=0x3780, AUTO_MENU_ROWS=8, MOTION_SLOT=281, TARGET_SLOT, WAIT_SLOT, FOCUS_SLOT };
static z72_open_setup_choice open_page;

static struct {
    z72_u32 header[6],title[24],rows[AUTO_MENU_ROWS][7],maps[AUTO_MENU_ROWS];
    z72_u32 events[AUTO_MENU_ROWS][ROTATION_EVENTS][4],callbacks[5];
} auto_views[AUTO_VIEWS];
static z72_u32 auto_view,auto_root_row,auto_root_layout[4];
static const unsigned char auto_counts[AUTO_VIEWS]={
    AUTO_MENU_ROWS,2,AC_SIZE_CHOICES,AC_MOTION_CHOICES,AC_SPEED_CHOICES,AC_TARGET_CHOICES,
    AC_SHOT_CHOICES,AC_WAIT_CHOICES,2
};
/* Choice views 2-7: settings field and first label. */
static const unsigned char auto_shifts[AUTO_VIEWS]={
    0,0,AC_SUBJECT_SHIFT,AC_MOTION_SHIFT,AC_SPEED_SHIFT,AC_TARGET_SHIFT,AC_SHOTS_SHIFT,AC_WAIT_SHIFT,
    AC_UNFOCUSED_SHIFT
};
static const unsigned char auto_masks[AUTO_VIEWS]={
    0,0,AC_SUBJECT_MASK,AC_MOTION_MASK,AC_SPEED_MASK,AC_TARGET_MASK,AC_SHOTS_MASK,AC_WAIT_MASK,
    AC_UNFOCUSED_MASK
};
static const unsigned char auto_first_choice[AUTO_VIEWS]={
    TEXT_TITLE,0,TEXT_SUBJECT_OFF,TEXT_MOTION_OFF,TEXT_SPEED_1,TEXT_TARGET_FULL,TEXT_SHOTS_1,TEXT_WAIT_0,
    TEXT_FOCUS_SKIP
};
/* Native list layouts by visible row count: 2, 3, 5, 6 and 7 rows. */
static const z72_u32 auto_layouts[AUTO_VIEWS]={
    0,0,0x1187c550u,0x1187c550u,0x1187c540u,0x1187c510u,0x1187c560u,0x1187c560u,0x1187c500u
};

static u32 status(void) { return auto_armed() ? Z72_VALUE_ON : Z72_VALUE_OFF; }

static void set_text_status(u32 *row,u32 slot,const char *value)
{
    if (!WORD(0xb20287b8u+12*slot)) {
        row[4]=0x1001u;
        row[5]=0xd7u;
        return;
    }
    CALL(0x10636a07u,void,const char *,u32,u32)(value,slot,2);
    row[4]=0x1009u;
    row[5]=slot;
}

static void refresh_root(void)
{
    /* Nikon value pictures where Nikon has the value; otherwise the 20 px text
     * slot, at most four cells (80 px). The choice lists keep the full wording. */
    static const char *const motions[]={"OFF","ANY","<-","->","UP","DOWN"};
    static const char *const targets[]={"FULL","1/2","1/3"};
    static const char *const waits[]={"0s","2s","5s","10s","30s","1m","5m"};
    static const char *const unfocused[]={"SKIP","FIRE"};
    static const unsigned short wait_images[]={0,Z72_VALUE_2S,Z72_VALUE_5S,Z72_VALUE_10S,0,0,0};
    u32 value=auto_options();
    u32 (*rows)[7]=auto_views[ROOT_VIEW].rows;
    rows[0][5]=status();
    u32 size=ac_subject_size(value);
    z72_value_image(rows[1],size ? z72_value_digit(size) : Z72_VALUE_OFF);
    u32 motion=ac_motion(value);
    if (!motion) z72_value_image(rows[2],Z72_VALUE_OFF);
    else set_text_status(rows[2],MOTION_SLOT,motions[motion]);
    z72_value_image(rows[3],z72_value_digit(ac_speed(value)));
    set_text_status(rows[4],TARGET_SLOT,targets[ac_target(value)]);
    u32 shots=ac_shots(value);
    z72_value_image(rows[5],shots<10u ? z72_value_digit(shots) : shots==10u ? Z72_VALUE_10 : Z72_VALUE_20);
    u32 wait=ac_field(value,AC_WAIT_SHIFT,AC_WAIT_MASK);
    if (wait_images[wait]) z72_value_image(rows[6],wait_images[wait]);
    else set_text_status(rows[6],WAIT_SLOT,waits[wait]);
    set_text_status(rows[7],FOCUS_SLOT,unfocused[ac_fire_unfocused(value)]);
}

static u32 auto_show(z72_u32 view)
{
    u32 old=auto_view;
    if (!view) refresh_root();
    auto_view=view;
    u32 result=z72_setup_menu_show_child(auto_views[old].header,auto_views[view].header,auto_views[view].callbacks);
    if (result) auto_view=old;
    return result;
}

static void auto_page_init(const z72_u32 *page)
{
    unsigned row=auto_root_row;
    if (auto_view==ENABLE_VIEW) row=!auto_armed();
    else if (auto_view) row=ac_field(auto_options(),auto_shifts[auto_view],auto_masks[auto_view]);
    unsigned id=AUTO_MENU_ID+8*auto_view+row;
    if (CALL(0x1063bf77u,z72_u32,void)()!=1)
        CALL(0x10638983u,void,const z72_u32 *,z72_u32)(page,id);
    CALL(0x1063ac0du,void,const z72_u32 *,z72_u32,z72_u32)(page,id,1);
}

static z72_u32 auto_open(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    auto_root_row=auto_view=0;
    refresh_root();
    return open_page(auto_views[0].header,auto_views[0].callbacks);
}
static z72_u32 auto_back(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{ (void)a; (void)b; (void)c; (void)d; return auto_show(0); }

static z72_u32 auto_pick(z72_u32 row)
{
    if (!auto_view) { auto_root_row=row; return auto_show(row+1); }
    if (row>=auto_counts[auto_view]) return 1;
    if (auto_view==ENABLE_VIEW) {
        if (row) auto_disarm(AUTO_DISARM_MENU);
        else if (!auto_arm()) return 1;
    } else {
        unsigned shift=auto_shifts[auto_view],mask=(unsigned)auto_masks[auto_view]<<shift;
        if (!auto_save((auto_options()&~mask)|(row<<shift))) return 1;
    }
    z72_photo_menu_refresh_status(&auto_menu);
    return auto_show(0);
}
#define AUTO_MENU_ACTION(n) \
static z72_u32 auto_pick_##n(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d) \
{ (void)a; (void)b; (void)c; (void)d; return auto_pick(n); }
AUTO_MENU_ACTION(0)
AUTO_MENU_ACTION(1)
AUTO_MENU_ACTION(2)
AUTO_MENU_ACTION(3)
AUTO_MENU_ACTION(4)
AUTO_MENU_ACTION(5)
AUTO_MENU_ACTION(6)
AUTO_MENU_ACTION(7)
#undef AUTO_MENU_ACTION

static struct z72_menu_page bind_page(u32 first,z72_open_setup_choice opener)
{
    const z72_u32 *stock=(const z72_u32 *)0xb18545fcu;
    const z72_u32 *setup=(const z72_u32 *)Z72_SETUP_MENU;
    open_page=opener;
    const z72_u32 *events=(const z72_u32 *)WORD(stock[4]);
    const z72_menu_callback actions[AUTO_MENU_ROWS]={auto_pick_0,auto_pick_1,auto_pick_2,auto_pick_3,
        auto_pick_4,auto_pick_5,auto_pick_6,auto_pick_7};
    auto_root_layout[0]=auto_counts[ROOT_VIEW];
    for (unsigned i=1;i<4;++i) auto_root_layout[i]=((const z72_u32 *)setup[1])[i];
    for (unsigned view=0;view<AUTO_VIEWS;++view) {
        z72_u32 *header=auto_views[view].header,*title=auto_views[view].title;
        header[0]=view ? stock[0] : setup[0];
        header[1]=view==ROOT_VIEW ? (z72_u32)auto_root_layout : view==ENABLE_VIEW ? stock[1] : auto_layouts[view];
        header[2]=(z72_u32)title;
        header[3]=(z72_u32)auto_views[view].rows;
        header[4]=(z72_u32)auto_views[view].maps;
        unsigned count=auto_counts[view];
        header[5]=(count<<16)|count;
        for (unsigned i=0;i<24;++i) title[i]=((const z72_u32 *)stock[2])[i];
        title[0]=first+TEXT_TITLE+(view ? view-1 : 0);
        title[1]=1;
        for (unsigned row=0;row<count;++row) {
            z72_u32 *item=auto_views[view].rows[row];
            const z72_u32 *stock_row=(const z72_u32 *)(view ? stock[3] : setup[3]);
            for (unsigned col=0;col<7;++col) item[col]=stock_row[col];
            item[0]=view==ENABLE_VIEW ? stock_row[row*7] : first+auto_first_choice[view]+row;
            item[1]=item[2]=0xffff;
            item[3]=0;
            item[4]=view ? 0x1000u : 0x1001u;
            item[5]=view ? 0xffffu : 0xd7u;
            item[6]=AUTO_MENU_ID+view*8+row;
            for (unsigned i=0;i<ROTATION_EVENTS;++i) {
                z72_u32 *event=auto_views[view].events[row][i];
                for (unsigned col=0;col<4;++col) event[col]=events[i*4+col];
                if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d || event[0]==0x252) {
                    event[1]=(z72_u32)actions[row]; event[2]=0; event[3]=0x430;
                }
                if (event[0]==0x256 || event[0]==0x271 || event[0]==0x2cf || event[0]==0x27f) {
                    event[1]=view ? (z72_u32)auto_back : 0; event[2]=0; event[3]=view ? 0x430 : 0x431;
                }
            }
            auto_views[view].maps[row]=(z72_u32)auto_views[view].events[row];
        }
        for (unsigned i=0;i<5;++i) auto_views[view].callbacks[i]=WORD(0x10969c14u+4*i);
        auto_views[view].callbacks[0]=(z72_u32)auto_page_init;
    }
    return (struct z72_menu_page){auto_views[0].header,auto_views[0].callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][TEXT_END]={
        {
            u"Auto capture",u"Subject detection",u"Motion",u"Motion speed",
            u"Target area",u"Shots per trigger",u"Wait after shooting",u"If not in focus",
            u"OFF",u"1 (2.5% of frame)",u"2 (5% of frame)",u"3 (10% of frame)",u"4 (15% of frame)",u"5 (20% of frame)",
            u"OFF",u"Any direction",u"Moving left",u"Moving right",u"Moving up",u"Moving down",
            u"1 (5 s across frame)",u"2 (4 s across frame)",u"3 (3 s across frame)",u"4 (2 s across frame)",
            u"5 (1 s across frame)",
            u"Full frame",u"Center 1/2",u"Center 1/3",
            u"1",u"2",u"3",u"4",u"5",u"10",u"20",
            u"0 s",u"2 s",u"5 s",u"10 s",u"30 s",u"1 min",u"5 min",
            u"Skip the burst",u"Fire anyway",
        },
        {
            u"自动拍摄",u"主体检测",u"运动",u"运动速度",
            u"目标区域",u"每次拍摄张数",u"拍摄后等待",u"未合焦时",
            u"关闭",u"1 (画面的2.5%)",u"2 (画面的5%)",u"3 (画面的10%)",u"4 (画面的15%)",u"5 (画面的20%)",
            u"关闭",u"任意方向",u"向左移动",u"向右移动",u"向上移动",u"向下移动",
            u"1 (5秒穿过画面)",u"2 (4秒穿过画面)",u"3 (3秒穿过画面)",u"4 (2秒穿过画面)",
            u"5 (1秒穿过画面)",
            u"全画面",u"中央1/2",u"中央1/3",
            u"1",u"2",u"3",u"4",u"5",u"10",u"20",
            u"0秒",u"2秒",u"5秒",u"10秒",u"30秒",u"1分钟",u"5分钟",
            u"不拍摄",u"仍然拍摄",
        },
        {
            u"自動拍攝",u"主體偵測",u"移動",u"移動速度",
            u"目標區域",u"每次拍攝張數",u"拍攝後等待",u"未合焦時",
            u"關閉",u"1 (畫面的2.5%)",u"2 (畫面的5%)",u"3 (畫面的10%)",u"4 (畫面的15%)",u"5 (畫面的20%)",
            u"關閉",u"任意方向",u"向左移動",u"向右移動",u"向上移動",u"向下移動",
            u"1 (5秒穿過畫面)",u"2 (4秒穿過畫面)",u"3 (3秒穿過畫面)",u"4 (2秒穿過畫面)",
            u"5 (1秒穿過畫面)",
            u"全畫面",u"中央1/2",u"中央1/3",
            u"1",u"2",u"3",u"4",u"5",u"10",u"20",
            u"0秒",u"2秒",u"5秒",u"10秒",u"30秒",u"1分鐘",u"5分鐘",
            u"不拍攝",u"仍然拍攝",
        },
    };
    return labels[language][offset];
}

const struct z72_feature_setup auto_menu={
    .group=Z72_PHOTO_GROUP,.label_count=TEXT_END,.label=label,
    .open=auto_open,.value=status,.bind_page=bind_page
};
