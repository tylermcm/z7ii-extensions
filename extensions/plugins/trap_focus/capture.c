/* SPDX-License-Identifier: MIT */
#include "trap.h"
#include "services.h"
#include "photo_menu.h"
#include "status_icons.h"

static void register_services(struct z72_services *services)
{
    services->trap_options=trap_options;
}

static void refresh(void) { z72_photo_menu_refresh_status(&trap_menu); }

static z72_u32 status_icon_id;

static void bind_status_icon(z72_u32 first_label,z72_u32 first_icon)
{
    (void)first_label;
    status_icon_id=first_icon;
}

static z72_u32 status_icon(void)
{
    /* Paused while Auto capture is on, whose own icon needs the place. */
    if (z72_services->auto_armed && z72_services->auto_armed()) return 0;
    return trap_available() && (trap_options()&TRAP_ENABLED) ? status_icon_id : 0;
}

static const struct z72_icon_resource status_images[]={
    {0,sizeof(status_trap),{0,0},status_trap},
};
static const struct z72_menu_resources status_resources={
    .icons=sizeof(status_images)/sizeof(*status_images),.images=status_images,.bind=bind_status_icon
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_trap_focus={
    .setup=&trap_menu,.settings_profiles=trap_settings_profiles,.reset_custom=trap_reset_custom,.install_hooks=refresh,
    .register_services=register_services,
    .resources=&status_resources,.photo_status_icon=status_icon
};
