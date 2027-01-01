/* SPDX-License-Identifier: MIT */
#include "pre_capture.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "value_images.h"
#include "value_pictures.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL

enum { ROOT, SWITCH, TIME, START, TYPE, VIEW_COUNT, ROW_COUNT=4 };
enum {
    TITLE, SWITCH_TITLE, TIME_TITLE, START_TITLE, TYPE_TITLE, ON, OFF, TIME_03, TIME_05,
    TIME_07, TIME_10, HALF_PRESS, AF_ON, EITHER, RAW_JPEG, JPEG, RAW, LABEL_COUNT
};
enum { ROW_ID=0x2e80u, TIME_SLOT=296u, START_SLOT, TYPE_SLOT };
static const unsigned char counts[]={4,2,4,3,3};
static const unsigned char first_label[]={SWITCH_TITLE,ON,TIME_03,HALF_PRESS,RAW_JPEG};
static const unsigned char shifts[]={0,0,0,2};
static const unsigned char type_bits[]={0,PRE_JPEG_BIT,PRE_RAW_BIT};
static struct {
    u32 header[6],title[24],rows[ROW_COUNT][7],maps[ROW_COUNT];
    u32 events[ROW_COUNT][ROTATION_EVENTS][4];
} views[VIEW_COUNT];
static u32 callbacks[5],root_layout[4],view,root_row;
static z72_open_setup_choice open_page;

static int valid(u32 word)
{
    return word<(PRE_RAW_BIT<<1) && ((word>>2)&3u)<3u && (word&PRE_TYPE_BITS)!=PRE_TYPE_BITS;
}
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("PREDEV",0x31455250u,valid);
static u32 options=PRE_DEFAULT_OPTIONS;

static void apply_options(u32 value)
{
    __atomic_store_n(&options,value,__ATOMIC_RELEASE);
    pre_capture_apply_options(value);
}

static int restore(const u32 *words,u32 count)
{
    (void)count;
    int on=!!(words[0]&PRE_SWITCH_ON);
    if (pre_capture_config_busy() || (on && !pre_capture_can_enable())) return 0;
    apply_options(words[0]);
    if (on!=(int)pre_capture_switch_on()) pre_capture_request_switch(on);
    return 1;
}

static const u32 defaults[]={PRE_DEFAULT_OPTIONS};
const struct extension_settings_profile pre_capture_profiles[]={
    {.file=&settings,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

int pre_capture_saved_on(void)
{
    return (__atomic_load_n(&options,__ATOMIC_ACQUIRE)&PRE_SWITCH_ON)!=0;
}

static int save_options(u32 next)
{
    if (!extension_settings_save(&settings,next)) return 0;
    apply_options(next);
    return 1;
}

/* Reset custom settings: switch off and restore the default options. While a
 * buffer is configured only the switch changes, as the menu allows then. */
int pre_capture_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) {
        if (state[0]&PRE_SWITCH_ON) pre_capture_request_switch(0);
        return 1;
    }
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=options; return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] :
        pre_capture_config_busy() ? options&~(u32)PRE_SWITCH_ON : PRE_DEFAULT_OPTIONS;
    if (phase==Z72_RESET_RESTORE) {
        if (!extension_settings_save(&settings,next)) return 0;
        __atomic_store_n(&options,next,__ATOMIC_RELEASE);
        pre_capture_apply_options(next);
        return 1;
    }
    return next==options || save_options(next);
}

static u32 status(void) { return pre_capture_switch_on() ? 0xd2u : 0xd1u; }
static u32 changed(void)
{ return pre_capture_switch_on() || __atomic_load_n(&options,__ATOMIC_ACQUIRE)!=PRE_DEFAULT_OPTIONS; }

static void text_status(u32 row,u32 slot,u32 image,const char *text)
{
    u32 *item=views[ROOT].rows[row];
    if (image) {
        z72_value_image(item,image);
        return;
    }
    if (!text || !WORD(0xb20287b8u+12u*slot)) {
        z72_value_image(item,Z72_VALUE_NONE);
        return;
    }
    CALL(0x10636a07u,void,const char *,u32,u32)(text,slot,2);
    item[4]=0x1009u;
    item[5]=slot;
}

static void refresh_root(void)
{
    static const char *const times[]={"0.3s",0,"0.7s",0};
    static const char *const starts[]={"SW1","AFON","ANY"};
    static const unsigned char start_pictures[]={Z72_PICTURE_SW1,Z72_PICTURE_AFON,Z72_PICTURE_ANY};
    static const u32 type_images[]={Z72_VALUE_RAW_JPEG,Z72_VALUE_JPEG,0};
    u32 value=__atomic_load_n(&options,__ATOMIC_ACQUIRE);
    u32 time=value&3u,start=(value>>2)&3u,type=pre_capture_option_type(value);
    const u32 time_images[]={time==0u ? z72_value_picture_id(Z72_PICTURE_0_3S) : 0,Z72_VALUE_HALF_SECOND,
                             time==2u ? z72_value_picture_id(Z72_PICTURE_0_7S) : 0,Z72_VALUE_1S};
    views[ROOT].rows[0][5]=status();
    text_status(1,TIME_SLOT,time_images[time],times[time]);
    text_status(2,START_SLOT,z72_value_picture_id(start_pictures[start]),starts[start]); /* valid(): start<3 */
    text_status(3,TYPE_SLOT,type_images[type],"RAW");
}

void pre_capture_refresh_menu(void)
{
    z72_photo_menu_refresh_status(&z72_pre_capture_menu);
    views[ROOT].rows[0][5]=status();
    if (WORD(ROTATION_PAGE+0x28)==(u32)views[ROOT].header)
        setup_set_row_status(ROTATION_PAGE,&views[ROOT].rows[0][5],0,status());
}

static u32 show(u32 next)
{
    u32 previous=view;
    if (next==ROOT) refresh_root();
    view=next;
    u32 result=z72_setup_menu_show_child(views[previous].header,views[next].header,callbacks);
    if (result) view=previous;
    return result;
}

static void page_init(const u32 *page)
{
    u32 row=view==ROOT ? root_row : view==SWITCH ? !pre_capture_switch_on() :
        view==TYPE ? pre_capture_option_type(options) : (options>>shifts[view])&3u;
    u32 id=ROW_ID+8u*view+row;
    if (CALL(0x1063bf77u,u32,void)()!=1) CALL(0x10638983u,void,const u32 *,u32)(page,id);
    if (view) CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    root_row=view=ROOT;
    refresh_root();
    return open_page(views[ROOT].header,callbacks);
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{ (void)a;(void)b;(void)c;(void)d; return show(ROOT); }

static u32 pick(u32 row)
{
    if (row>=counts[view]) return 1;
    if (view==ROOT) {
        root_row=row;
        return show(row+1);
    }
    if (view==SWITCH) {
        int on=row==0;
        if (on && !pre_capture_can_enable()) return 1;
        u32 next=(options&~(u32)PRE_SWITCH_ON)|(on ? PRE_SWITCH_ON : 0);
        if (!save_options(next)) return 1;
        pre_capture_request_switch(on);
        pre_capture_refresh_menu();
    } else {
        if (pre_capture_config_busy()) return 1;
        u32 next;
        if (view==TYPE) next=(options&~(u32)PRE_TYPE_BITS)|type_bits[row];
        else {
            u32 shift=shifts[view];
            next=(options&~(3u<<shift))|(row<<shift);
        }
        if (!save_options(next)) return 1;
    }
    return show(ROOT);
}

#define PICK(n) static u32 pick_##n(u32 a,u32 b,u32 c,u32 d) \
{ (void)a;(void)b;(void)c;(void)d; return pick(n); }
PICK(0) PICK(1) PICK(2) PICK(3)
#undef PICK

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const u32 *choice=(const u32 *)0xb18545fcu,*setup=(const u32 *)Z72_SETUP_MENU;
    const u32 *events=(const u32 *)WORD(choice[4]);
    const z72_menu_callback actions[]={pick_0,pick_1,pick_2,pick_3};
    const u32 layouts[]={(u32)root_layout,choice[1],0x1187c530u,0x1187c510u,0x1187c510u};
    open_page=opener;
    root_layout[0]=ROW_COUNT;
    for (u32 i=1;i<4;++i) root_layout[i]=WORD(setup[1]+i*4);
    for (u32 i=0;i<VIEW_COUNT;++i) {
        const u32 *stock=i ? choice : setup;
        u32 *header=views[i].header,*title=views[i].title;
        for (u32 j=0;j<24;++j) title[j]=WORD(choice[2]+j*4);
        title[0]=text+i;
        title[1]=1;
        u32 count=counts[i];
        header[0]=stock[0]; header[1]=layouts[i]; header[2]=(u32)title;
        header[3]=(u32)views[i].rows; header[4]=(u32)views[i].maps; header[5]=(count<<16)|count;
        for (u32 j=0;j<count;++j) {
            u32 *row=views[i].rows[j];
            row[0]=text+first_label[i]+j;
            row[1]=row[2]=0xffffu;
            row[4]=i ? 0x1000u : 0x1001u;
            row[5]=i ? 0xffffu : 0xd7u;
            row[6]=ROW_ID+i*8u+j;
            views[i].maps[j]=(u32)views[i].events[j];
            for (u32 k=0;k<ROTATION_EVENTS;++k) {
                u32 *event=views[i].events[j][k];
                for (u32 col=0;col<4;++col) event[col]=events[k*4u+col];
                if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d || event[0]==0x252) {
                    event[1]=(u32)actions[j]; event[2]=0; event[3]=0x430;
                } else if (event[0]==0x256 || event[0]==0x271 || event[0]==0x2cf || event[0]==0x27f) {
                    event[1]=i ? (u32)back : 0; event[2]=0; event[3]=i ? 0x430 : 0x431;
                }
            }
        }
    }
    for (u32 i=1;i<5;++i) callbacks[i]=WORD(0x10969c14u+i*4u);
    callbacks[0]=(u32)page_init;
    return (struct z72_menu_page){views[ROOT].header,callbacks};
}

/* Help text for the ? key, with Nikon-style explicit line breaks. */
static const unsigned short *const help_text[][1]={
    {
        u"Save pictures taken just before the\n"
        u"shutter-release button is pressed all\n"
        u"the way.\n"
        u"Hold the start control (half-press or\n"
        u"AF-ON) to start buffering, then press\n"
        u"the shutter-release button all the\n"
        u"way. Frames from the chosen time\n"
        u"before the full press are saved, and\n"
        u"shooting continues while the button\n"
        u"is held.\n"
        u"Pre-capture time:\n"
        u"How much time before the full press\n"
        u"is kept.\n"
        u"While pre-capture is on, the camera\n"
        u"uses silent photography and\n"
        u"Continuous H (extended). Your\n"
        u"settings return when it is turned\n"
        u"off.\n"
        u"The number of frames kept depends on\n"
        u"the memory card and file size.\n"
        u"Turn off pixel shift and any photo\n"
        u"effects that require single frame.",
    },
    {
        u"保存完全按下快门释放按钮之前拍\n"
        u"摄的照片。\n"
        u"按住启动按钮(半按快门或AF-ON)\n"
        u"开始预拍摄，然后完全按下快门释\n"
        u"放按钮。全按前所选时间内的照片\n"
        u"会被保存，按住按钮期间继续拍摄。\n"
        u"预拍摄时间：\n"
        u"保存全按前多长时间内的照片。\n"
        u"开启时，照相机使用静音拍摄和高\n"
        u"速连拍(延长)；关闭后恢复原来的\n"
        u"设定。\n"
        u"可保存的张数取决于存储卡和文件\n"
        u"大小。请关闭像素变化拍摄和要求\n"
        u"单张拍摄的照片效果。",
    },
    {
        u"儲存完全按下快門之前拍攝的照片。\n"
        u"按住啟動按鍵(半按快門或AF-ON)\n"
        u"開始預拍攝，然後完全按下快門。\n"
        u"全按前所選時間內的照片會被儲存，\n"
        u"按住按鍵期間繼續拍攝。\n"
        u"預拍攝時間：\n"
        u"儲存全按前多長時間內的照片。\n"
        u"開啟時，相機使用靜音拍攝和高速\n"
        u"連拍(延長)，關閉後恢復原來的設\n"
        u"定。\n"
        u"可儲存的張數因記憶卡和檔案大小\n"
        u"而異。請關閉像素變化拍攝和需\n"
        u"要單張拍攝的相片效果。",
    },
};

static const unsigned short *label(u32 language,u32 index)
{
    if (index==LABEL_COUNT) return help_text[language][0];
    static const unsigned short *const labels[][LABEL_COUNT]={
        {u"Pre-capture",u"Pre-capture switch",u"Pre-capture time",u"Start mode",u"File type",u"ON",u"OFF",
         u"0.3 s",u"0.5 s",u"0.7 s",u"1.0 s",u"Half-press only",u"AF-ON only",u"Half-press or AF-ON",u"RAW+JPEG",u"JPEG",u"RAW"},
        {u"预拍摄",u"预拍摄开关",u"预拍摄时间",u"预拍摄启动方式",u"预拍摄类型",u"开启",u"关闭",
         u"0.3 s",u"0.5 s",u"0.7 s",u"1.0 s",u"仅半按快门",u"仅 AF-ON",u"半按快门或 AF-ON",u"RAW+JPEG",u"JPEG",u"RAW"},
        {u"預拍攝",u"預拍攝開關",u"預拍攝時間",u"預拍攝啟動方式",u"預拍攝類型",u"開啟",u"關閉",
         u"0.3 s",u"0.5 s",u"0.7 s",u"1.0 s",u"僅半按快門",u"僅 AF-ON",u"半按快門或 AF-ON",u"RAW+JPEG",u"JPEG",u"RAW"}
    };
    return labels[language][index];
}

const struct z72_feature_setup z72_pre_capture_menu={
    .group=Z72_PHOTO_GROUP,.label_count=LABEL_COUNT+1,.label=label,.open=open,.value=status,.bind_page=bind_page,
    .help=LABEL_COUNT,.changed=changed
};
