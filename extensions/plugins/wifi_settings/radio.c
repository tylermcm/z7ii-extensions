/* SPDX-License-Identifier: MIT */
#include "wifi_settings.h"
#include "wireless.h"
#include "services.h"

#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum { INIT_NATIVE=0x10476fcdu, INIT_SLOT_0=0xb2bf7b30u, INIT_SLOT_1=0xb2bf7b44u };

static const unsigned char countries[Z72_WIFI_REGION_BODY][3]=Z72_WIFI_COUNTRIES;
static const u32 revisions[Z72_WIFI_REGION_BODY]=Z72_WIFI_COUNTRY_REVISIONS;

static u32 wifi_init(void)
{
    u32 region=wifi_settings_options()&Z72_WIFI_REGION_MASK;
    if (region==Z72_WIFI_REGION_BODY || BYTE(0xb29a198du))
        return CALL(INIT_NATIVE,u32,void)();

    /* These two PC slots use the same native callbacks, country prerequisite
     * and asynchronous submit. The selected string must outlive the caller. */
    CALL(0x1047b403u,u32,u32)(0x10476fa7u);
    CALL(0x1047b445u,u32,u32)(0x10476f83u);
    u32 native_country[3];
    if (!CALL(0x103a49fdu,u32,u32 *)(native_country)) return 0;
    struct {
        u32 first,second,country_enabled;
        const unsigned char *country;
        u32 revision,context;
    } request={0,1,1,countries[region],revisions[region],0};
    u32 result=CALL(0x1047b475u,u32,const void *,u32)(&request,0x10476f61u);
    if (result) BYTE(0xb29a198cu)=1;
    return result;
}

static void wifi_install(void)
{
    if (WORD(INIT_SLOT_0)!=INIT_NATIVE || WORD(INIT_SLOT_1)!=INIT_NATIVE ||
        !z72_wireless_available()) return;
    __atomic_store_n(&WORD(INIT_SLOT_0),(u32)wifi_init,__ATOMIC_RELEASE);
    __atomic_store_n(&WORD(INIT_SLOT_1),(u32)wifi_init,__ATOMIC_RELEASE);
}

static void register_services(struct z72_services *services)
{
    services->wifi_options=wifi_settings_options;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_wifi_settings={
    .register_services=register_services,
    .load_settings=wifi_settings_load,.install_hooks=wifi_install,.setup=&wifi_settings_menu
};
