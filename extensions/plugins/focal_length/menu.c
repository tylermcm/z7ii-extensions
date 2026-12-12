/* SPDX-License-Identifier: MIT */
#include "focal.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { FOCAL_ENABLE_ID=0x3340u };
static u32 enabled=1;
static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("FOCALDEV",0x31434f46u,valid);

int focal_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE)!=0; }

static void restore(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&enabled,value<0 ? 1u : (u32)value,__ATOMIC_RELEASE);
}

static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static u32 *parent_status,parent_row;

static u32 status(void) { return focal_enabled() ? 0xd2u : 0xd1u; }

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],FOCAL_ENABLE_ID+!focal_enabled());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (value==(u32)focal_enabled()) return 0;
    if (!extension_settings_save(&config,value)) return 1;
    __atomic_store_n(&enabled,value,__ATOMIC_RELEASE);
    setup_switch_set_status(parent_status,parent_row,value);
    return 0;
}

static int reset(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=focal_enabled(); return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : 1;
    if (phase==Z72_RESET_APPLY && (u32)focal_enabled()==next) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    __atomic_store_n(&enabled,next,__ATOMIC_RELEASE);
    if (parent_status) setup_switch_set_status(parent_status,parent_row,next);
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
    setup_switch_prepare(&choice,FOCAL_ENABLE_ID,actions,init);
    choice.title[0]=label;
    choice.title[1]=1;
    parent_status=status_cell;
    parent_row=row;
    open_choice=opener;
    return &choice;
}

static const struct z72_feature_setup setup={
    .group=Z72_SETUP_GROUP,.labels={u"Focal length display",u"焦距显示",u"焦距顯示"},
    .open=open,.value=status,.prepare=prepare
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_focal_length={
    .setup=&setup,.prepare_hooks=focal_ready,.load_settings=restore,.reset_custom=reset,
    .update_live=focal_before_live,.after_live=focal_after_live
};
