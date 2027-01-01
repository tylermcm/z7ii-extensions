/* SPDX-License-Identifier: MIT */
#include "trap.h"
#include "photo_menu.h"
#include "setup_switch.h"
#include "menu_font.h"
#include "glyphs.h"
#include "value_images.h"
#include "value_pictures.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL
enum { TEXT_TITLE,TEXT_START,TEXT_COUNT,TEXT_SHUTTER,TEXT_AF_ON,
       TEXT_EITHER,TEXT_CONTINUOUS,TEXT_ONE,TEXT_TWO,TEXT_THREE,TEXT_FOUR,TEXT_FIVE,
       TEXT_TEN,TEXT_TWENTY,TEXT_END };
enum { ENABLE_VIEW=1,START_VIEW,COUNT_VIEW,START_SLOT=287 };
enum { TRAP_MENU_ID=0x2e00, TRAP_MENU_ROWS=7, TRAP_MENU_VIEWS=4 };
static z72_open_setup_choice open_page;

static struct {
    z72_u32 header[6],title[24],rows[TRAP_MENU_ROWS][7],maps[TRAP_MENU_ROWS];
    z72_u32 events[TRAP_MENU_ROWS][ROTATION_EVENTS][4],callbacks[5];
} trap_views[TRAP_MENU_VIEWS];
static z72_u32 trap_view,trap_root_row,trap_root_layout[4];
static const unsigned char trap_counts[]={3,2,4,TRAP_SHOT_OPTIONS};
static const unsigned char trap_shifts[]={0,TRAP_START_SHIFT,TRAP_SHOTS_SHIFT};
static const unsigned char trap_masks[]={TRAP_ENABLED,TRAP_START_MASK,7};
static const unsigned short trap_first_choice[]={
    0,TEXT_SHUTTER,TEXT_ONE
};

static u32 status(void) { return trap_available() && (trap_options()&TRAP_ENABLED) ? 0xd2u : 0xd1u; }

static u32 changed(void) { return trap_options()!=TRAP_DEFAULT; }

static void set_text_status(u32 *row,u32 slot,u32 image,const char *value)
{
    if (image) {
        z72_value_image(row,image);
        return;
    }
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
    /* Nikon's value pictures, or ones composed from its letters; the text
     * slot only if a picture could not be made. The choice page keeps the
     * full wording. */
    static const char *const starts[]={"SW1","AFON","ANY"};
    static const unsigned char start_pictures[]={Z72_PICTURE_SW1,Z72_PICTURE_AFON,Z72_PICTURE_ANY};
    u32 value=trap_options(),start=(value>>TRAP_START_SHIFT)&TRAP_START_MASK;
    u32 shots=value>>TRAP_SHOTS_SHIFT; /* 1-5, 10, 20 shots */
    trap_views[0].rows[0][5]=status();
    if (start==TRAP_CONTINUOUS) z72_value_image(trap_views[0].rows[1],Z72_VALUE_AUTO);
    else set_text_status(trap_views[0].rows[1],START_SLOT,z72_value_picture_id(start_pictures[start]),starts[start]);
    z72_value_image(trap_views[0].rows[2],shots<5u ? z72_value_digit(shots+1u) :
                                          shots==5u ? Z72_VALUE_10 : Z72_VALUE_20);
}

static u32 trap_show(z72_u32 view)
{
    u32 old=trap_view;
    if (!view) refresh_root();
    trap_view=view;
    u32 result=z72_setup_menu_show_child(trap_views[old].header,trap_views[view].header,trap_views[view].callbacks);
    if (result) trap_view=old;
    return result;
}

static void trap_page_init(const z72_u32 *page)
{
    unsigned row=trap_root_row;
    if (trap_view==ENABLE_VIEW) row=status()!=0xd2u;
    else if (trap_view)
        row=(trap_options()>>trap_shifts[trap_view-1])&trap_masks[trap_view-1];
    unsigned id=TRAP_MENU_ID+8*trap_view+row;
    if (CALL(0x1063bf77u,z72_u32,void)()!=1)
        CALL(0x10638983u,void,const z72_u32 *,z72_u32)(page,id);
    CALL(0x1063ac0du,void,const z72_u32 *,z72_u32,z72_u32)(page,id,1);
}

static z72_u32 trap_open(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    trap_root_row=trap_view=0;
    refresh_root();
    return open_page(trap_views[0].header,trap_views[0].callbacks);
}
static z72_u32 trap_back(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{ (void)a; (void)b; (void)c; (void)d; return trap_show(0); }

static z72_u32 trap_pick(z72_u32 row)
{
    if (!trap_view) { trap_root_row=row; return trap_show(row+1); }
    if (row>=trap_counts[trap_view]) return 1;
    unsigned shift=trap_shifts[trap_view-1],mask=(unsigned)trap_masks[trap_view-1]<<shift;
    unsigned value=trap_view==ENABLE_VIEW ? !row : row;
    if (!trap_save((trap_options()&~mask)|(value<<shift))) return 1;
    z72_photo_menu_refresh_status(&trap_menu);
    return trap_show(0);
}
#define TRAP_MENU_ACTION(n) \
static z72_u32 trap_pick_##n(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d) \
{ (void)a; (void)b; (void)c; (void)d; return trap_pick(n); }
TRAP_MENU_ACTION(0)
TRAP_MENU_ACTION(1)
TRAP_MENU_ACTION(2)
TRAP_MENU_ACTION(3)
TRAP_MENU_ACTION(4)
TRAP_MENU_ACTION(5)
TRAP_MENU_ACTION(6)
#undef TRAP_MENU_ACTION

static struct z72_menu_page bind_page(u32 first,z72_open_setup_choice opener)
{
    const z72_u32 *stock=(const z72_u32 *)0xb18545fcu;
    const z72_u32 *setup=(const z72_u32 *)Z72_SETUP_MENU;
    open_page=opener;
    const z72_u32 *events=(const z72_u32 *)WORD(stock[4]);
    const z72_menu_callback actions[]={trap_pick_0,trap_pick_1,trap_pick_2,trap_pick_3,
        trap_pick_4,trap_pick_5,trap_pick_6};
    const z72_u32 layouts[]={(z72_u32)trap_root_layout,stock[1],0x1187c530u,0x1187c560u};
    trap_root_layout[0]=trap_counts[0];
    for (unsigned i=1;i<4;++i) trap_root_layout[i]=((const z72_u32 *)setup[1])[i];
    for (unsigned view=0;view<TRAP_MENU_VIEWS;++view) {
        z72_u32 *header=trap_views[view].header,*title=trap_views[view].title;
        header[0]=view ? stock[0] : setup[0];
        header[1]=layouts[view];
        header[2]=(z72_u32)title;
        header[3]=(z72_u32)trap_views[view].rows;
        header[4]=(z72_u32)trap_views[view].maps;
        unsigned count=trap_counts[view];
        header[5]=(count<<16)|count;
        for (unsigned i=0;i<24;++i) title[i]=((const z72_u32 *)stock[2])[i];
        title[0]=first+TEXT_TITLE+(view ? view-1 : 0);
        title[1]=1;
        for (unsigned row=0;row<count;++row) {
            z72_u32 *item=trap_views[view].rows[row];
            const z72_u32 *stock_row=(const z72_u32 *)(view ? stock[3] : setup[3]);
            for (unsigned col=0;col<7;++col) item[col]=stock_row[col];
            item[0]=view==ENABLE_VIEW ? stock_row[row*7] : first+(view ? trap_first_choice[view-1] : TEXT_TITLE)+row;
            item[1]=item[2]=0xffff;
            item[3]=0;
            item[4]=view ? 0x1000u : 0x1001u;
            item[5]=view ? 0xffffu : 0xd7u;
            item[6]=TRAP_MENU_ID+view*8+row;
            for (unsigned i=0;i<ROTATION_EVENTS;++i) {
                z72_u32 *event=trap_views[view].events[row][i];
                for (unsigned col=0;col<4;++col) event[col]=events[i*4+col];
                if (event[0]==0x257 || event[0]==0x25c || event[0]==0x27d || event[0]==0x252) {
                    event[1]=(z72_u32)actions[row]; event[2]=0; event[3]=0x430;
                }
                if (event[0]==0x256 || event[0]==0x271 || event[0]==0x2cf || event[0]==0x27f) {
                    event[1]=view ? (z72_u32)trap_back : 0; event[2]=0; event[3]=view ? 0x430 : 0x431;
                }
            }
            trap_views[view].maps[row]=(z72_u32)trap_views[view].events[row];
        }
        for (unsigned i=0;i<5;++i) trap_views[view].callbacks[i]=WORD(0x10969c14u+4*i);
        trap_views[view].callbacks[0]=(z72_u32)trap_page_init;
    }
    return (struct z72_menu_page){trap_views[0].header,trap_views[0].callbacks};
}

/* Help text for the ? key, with Nikon-style explicit line breaks. */
static const unsigned short *const help_text[][1]={
    {
        u"The camera fires automatically when\n"
        u"the subject comes into focus at the\n"
        u"selected focus point.\n"
        u"Use MF: place the focus point where\n"
        u"the subject will be, hold the\n"
        u"shutter-release button halfway or\n"
        u"hold AF-ON, and turn the focus ring.\n"
        u"With Continuous detection, no button\n"
        u"needs to be held.\n"
        u"Shots per trigger:\n"
        u"The number of pictures taken each\n"
        u"time.\n"
        u"After a burst, trap focus waits until\n"
        u"focus is lost and found again.\n"
        u"Trap focus pauses when Auto capture,\n"
        u"Pre-capture or Pixel shift is on.",
    },
    {
        u"当所选对焦点处的主体合焦时，照\n"
        u"相机自动拍摄。\n"
        u"使用MF：将对焦点放在主体将要出\n"
        u"现的位置，半按快门释放按钮或按\n"
        u"住AF-ON，然后转动对焦环。选择\n"
        u"持续检测时无需按住按钮。\n"
        u"每次拍摄张数：\n"
        u"每次拍摄的照片张数。\n"
        u"拍摄一组后，照相机会等到失焦并\n"
        u"再次合焦后才再次拍摄。\n"
        u"开启自动拍摄、预拍摄或像素变化\n"
        u"拍摄时，陷阱对焦暂停。",
    },
    {
        u"當所選對焦點處的主體合焦時，相\n"
        u"機自動拍攝。\n"
        u"使用MF：將對焦點放在主體將要出\n"
        u"現的位置，半按快門或按住AF-ON，\n"
        u"然後轉動對焦環。選擇持續偵測時\n"
        u"無需按住按鍵。\n"
        u"每次拍攝張數：\n"
        u"每次拍攝的照片張數。\n"
        u"拍攝一組後，相機會等到失焦並再\n"
        u"次合焦後才再次拍攝。\n"
        u"啟用自動拍攝、預拍攝或像素變化\n"
        u"拍攝時，陷阱對焦暫停。",
    },
};

static const unsigned short *label(u32 language,u32 offset)
{
    if (offset==TEXT_END) return help_text[language][0];
    static const unsigned short *const labels[][TEXT_END]={
        {
            u"Trap focus",u"Start mode",u"Shots per trigger",u"Hold shutter button",
            u"Hold AF-ON button",u"Hold shutter button or AF-ON",u"Continuous detection",u"1",
            u"2",u"3",u"4",u"5",
            u"10",u"20",
        },
        {
            u"陷阱对焦",u"启动方式",u"每次拍摄张数",u"按住快门释放按钮",
            u"按住 AF-ON 按钮",u"按住快门释放按钮或者AF-ON按钮",u"持续检测",u"1",
            u"2",u"3",u"4",u"5",
            u"10",u"20",
        },
        {
            u"陷阱對焦",u"啟動方式",u"每次拍攝張數",u"按住快門",
            u"按住 AF-ON",u"按住快門或 AF-ON",u"持續偵測",u"1",
            u"2",u"3",u"4",u"5",
            u"10",u"20",
        },
    };
    return labels[language][offset];
}

static const unsigned short title_label[]={TEXT_TITLE};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),title_label,1};
const struct z72_feature_setup trap_menu={
    .group=Z72_PHOTO_GROUP,.label_count=TEXT_END+1,.label=label,.menu_font=&font,
    .open=trap_open,.value=status,.bind_page=bind_page,.help=TEXT_END,.changed=changed
};
