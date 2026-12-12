/* SPDX-License-Identifier: MIT */
#include "starlight.h"
#include "diagnostics.h"
#include "extension_settings.h"
#include "photo_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { STARLIGHT_ENABLE_ID=0x3620u };
static u32 enabled;
static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("STARLITE",0x31564c53u,valid);
static struct setup_switch_menu choice;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup starlight_menu;
int starlight_enabled(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE)!=0; }
static void restore(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&enabled,value==1,__ATOMIC_RELEASE);
}
static u32 status(void) { return starlight_enabled() && starlight_available() ? 0xd2u : 0xd1u; }

void starlight_activation_refused(void)
{
    z72_photo_menu_refresh_status(&starlight_menu);
}

static void init(const u32 *page)
{
    setup_switch_page_init(page,choice.title[0],STARLIGHT_ENABLE_ID+(status()==0xd1u));
}
static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return open_choice(choice.header,choice.callbacks);
}
static u32 save(u32 value)
{
    if (value && !starlight_available()) return 1;
    if (value==(u32)starlight_enabled()) return 0;
    if (!extension_settings_save(&config,value)) return 1;
    __atomic_store_n(&enabled,value,__ATOMIC_RELEASE);
    z72_photo_menu_refresh_status(&starlight_menu);
    return 0;
}
/* Placed as a Custom d item (Nikon's spot), so Reset custom settings turns it
 * off like Nikon's own Starlight view. */
static int reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    const u32 current=(u32)starlight_enabled();
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=current; return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : 0;
    if (next==current) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    __atomic_store_n(&enabled,next,__ATOMIC_RELEASE);
    z72_photo_menu_refresh_status(&starlight_menu);
    return 1;
}
static u32 on(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(1); }
static u32 off(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return save(0); }
static const struct setup_switch_menu *prepare(u32 label,u32 *cell,u32 row,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={on,off};
    setup_switch_prepare(&choice,STARLIGHT_ENABLE_ID,actions,init);
    choice.title[0]=label;choice.title[1]=1;
    (void)cell; (void)row;
    open_choice=opener;
    return &choice;
}
static const struct z72_feature_setup starlight_menu={
    .group=Z72_PHOTO_GROUP,.labels={u"Starlight view",u"星光视图",u"星光檢視"},
    .open=open,.value=status,.prepare=prepare
};
static const struct z72_diagnostics_source diagnostics={"starlight",starlight_diagnostics};

__attribute__((visibility("hidden"))) const struct z72_feature z72_starlight_view={
    .setup=&starlight_menu,.load_settings=restore,.reset_custom=reset_custom,.after_live=starlight_update,.after_live_idle=starlight_update,
    .diagnostics=&diagnostics
};
