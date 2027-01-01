/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "filter.h"
#include "extension_settings.h"

static int valid(z72_u32 value) { return z72_playback_filter_valid(value)!=0; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("FILTRDEV",0x31544c46u,valid);
static z72_u32 filter_settings;

z72_u32 filter_value(void) { return __atomic_load_n(&filter_settings,__ATOMIC_ACQUIRE); }

static void load(void)
{
    int value=extension_settings_select(&config);
    __atomic_store_n(&filter_settings,value<0 ? 0u : (z72_u32)value,__ATOMIC_RELEASE);
}

int filter_save(z72_u32 value)
{
    if (value==filter_value()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    __atomic_store_n(&filter_settings,value,__ATOMIC_RELEASE);
    return 1;
}

static void register_services(struct z72_services *services)
{
    services->filter_value=filter_value;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_filtered_playback={
    .register_services=register_services,
    .setup=&filter_setup,.playback_i=&filter_i_menu,
    .prepare_hooks=filter_menu_ready,.load_settings=load
};
