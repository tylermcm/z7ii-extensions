/* SPDX-License-Identifier: MIT */
#include "reacquire.h"
#include "photo_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { REACQUIRE_ENABLE_ID=0x3610u };
static u32 epoch; /* Odd while enabled, changes on each saved transition. */
static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("REACQDEV",0x31514352u,valid);

u32 reacquire_enabled_epoch(void)
{
    u32 value=__atomic_load_n(&epoch,__ATOMIC_ACQUIRE);
    return (value&1u) ? value : 0;
}

static void apply(const u32 *words,u32 count)
{
    (void)count;
    if (words[0]!=!!reacquire_enabled_epoch()) __atomic_add_fetch(&epoch,1u,__ATOMIC_RELEASE);
}

static const u32 defaults[]={0};
const struct extension_settings_profile reacquire_profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;

static u32 status(void) { return reacquire_enabled_epoch() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],REACQUIRE_ENABLE_ID+!reacquire_enabled_epoch());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (!extension_settings_save(&config,value)) return 1;
    z72_photo_menu_refresh_status(&reacquire_menu);
    return 0;
}

int reacquire_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    const u32 current=!!reacquire_enabled_epoch();
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=current; return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : 0;
    if (phase==Z72_RESET_APPLY && next==current) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    /* The save already applies a changed record. */
    apply(&next,1);
    return 1;
}

static u32 on(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(1);
}

static u32 off(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(0);
}

static const struct setup_switch_menu *prepare(u32 label,u32 *status_cell,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,REACQUIRE_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    (void)status_cell;
    (void)row;
    open_choice=opener;
    return &choice;
}

const struct z72_feature_setup reacquire_menu={
    .group=Z72_PHOTO_GROUP,.movie=&reacquire_menu,.labels={u"Reacquire after occlusion",u"遮挡后找回主体",u"遮擋後找回主體"},
    .open=open,.value=status,.prepare=prepare,
    .help_text={
        u"Try to find the tracked subject\nagain after brief occlusion.\nStart subject tracking first.",
        u"启动对象跟踪后，主体短暂被遮\n挡时，尝试找回原来的主体。",
        u"啟動主體追蹤後，主體短暫被遮\n擋時，嘗試找回原來的主體。",
    }
};
