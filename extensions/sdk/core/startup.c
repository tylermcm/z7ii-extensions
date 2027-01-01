/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "card_load_metrics.h"
#include "diagnostics.h"
#include "modules.h"
#include "jpeg_pipeline.h"
#include "extension_settings.h"
#include "user_settings.h"
#include "live_hooks.h"
#include "live_draw.h"
#include "feature_labels.h"
#include "menu_input.h"
#include "setup_switch.h"
#include "movie_menu.h"
#include "my_menu.h"
#include "photo_menu.h"
#include "photo_capture_hooks.h"
#include "photo_af.h"
#include "i_menu.h"
#include "f2_menu.h"
#include "playback.h"
#include "playback_menu.h"
#include "playback_i.h"
#include "graphics.h"
#include "photo_status.h"
#include "wireless.h"
#include "menu_placement.h"
#include "custom_menu.h"
#include "native_code_images.h"
#include "host_version.h"
#include "native_task.h"
#include "slave_peer.h"

static struct z72_menu_storage menu;
static const struct z72_card_load_api *card_load_stats;

const struct z72_card_load_api *z72_card_load_stats(void)
{
    return card_load_stats;
}

void z72_setup_menu_refresh_status(const struct z72_feature_setup *setup)
{
    z72_placement_refresh(setup);
}

static int has_live_keys,has_live_idle;

static void negotiate_slave_wake(void *unused)
{
    (void)unused;
    /* R5 loads the companion after the main entry returns. A failed or missing
     * companion must not leave a startup task polling for the rest of the boot. */
    for (z72_u32 attempt=0;attempt<200u;++attempt) {
        const volatile struct z72_slave_peer_header *header=z72_slave_peer_image();
        if (header && (!z72_slave_peer_wake_supported(header) || z72_slave_peer_notify())) break;
        if (attempt!=199u) ((void (*)(z72_u32))0x103dc539u)(100u);
    }
    for (;;) ((void (*)(void))0x101045f1u)(); /* tk_ext_tsk */
}

static z72_u32 dispatch_live_key(z72_u32 key,z72_u32 a,z72_u32 b,z72_u32 c)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        z72_u32 result=0;
        if (feature->consume_live_key && feature->consume_live_key(key,&result)) return result;
    }
    return Z72_LIVE_KEY_NATIVE(key,a,b,c);
}

static z72_u32 dispatch_input(z72_u32 packet,z72_u32 a,z72_u32 b,z72_u32 c)
{
    z72_f2_observe_input(packet);
    return z72_f2_route_input(packet,a,b,c);
}

static z72_u32 dispatch_live(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    if (z72_features_show_capture_review()) return 0;
    z72_user_settings_update();
    z72_photo_af_dial_update();
    z72_features_update_live();
    z72_photo_af_hud_before();
    z72_u32 output_before=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    z72_live_draw_begin();
    z72_u32 result=Z72_LIVE_UPDATE_NATIVE(a,b,c,d);
    z72_live_draw_end();
    z72_photo_af_hud_after();
    full_update_release();
    z72_features_after_live();
    z72_live_status_update(output_before);
    return result;
}

static z72_u32 dispatch_live_idle(z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d)
{
    if (z72_features_show_capture_review()) return 0;
    z72_user_settings_update();
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (z72_feature_registry[i]->before_live_idle) z72_feature_registry[i]->before_live_idle();
    z72_u32 output_before=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    z72_u32 result=Z72_LIVE_IDLE_NATIVE(a,b,c,d);
    full_update_release();
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (z72_feature_registry[i]->after_live_idle) z72_feature_registry[i]->after_live_idle();
    if (Z72_DISPLAY_WORD(0xb25519b8u)==1u) z72_live_status_update(output_before);
    return result;
}

z72_u32 z72_main(const struct z72_api *api)
{
    if (!api || api->abi!=Z72_ABI || api->size<sizeof(*api) || api->target!=Z72_TARGET) return 1;
    extension_settings_init();
    z72_modules_register();
    if (!z72_input_hook_ready() || !z72_live_update_hook_ready() || !z72_movie_ui_prepare() ||
        !z72_movie_dispatch_prepare() || !z72_photo_capture_hooks_ready() || !z72_features_prepare_hooks() || !z72_menu_input_prepare() ||
        !z72_display_packets_ready() || !z72_playback_prepare() ||
        !z72_graphics_prepare()) return 1;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        has_live_keys |= feature->consume_live_key!=0;
        has_live_idle |= feature->before_live_idle!=0 || feature->after_live_idle!=0 ||
                         feature->show_capture_review!=0 || feature->movie_status_icon!=0;
    }
    /* Even the last JPEG client can be disabled while single-shot limits are saved. */
    has_live_idle |= full_load_release();
    if (has_live_keys && Z72_LIVE_KEY_SLOT!=(z72_u32)Z72_LIVE_KEY_NATIVE) return 1;
    if (has_live_idle && (Z72_LIVE_IDLE_SLOT!=(z72_u32)Z72_LIVE_IDLE_NATIVE ||
        Z72_LIVE_IDLE_OTHER_SLOT!=(z72_u32)Z72_LIVE_IDLE_NATIVE)) return 1;
    if (!z72_user_settings_load()) return 1;
    z72_features_load_settings();
    z72_custom_menu_probe();
    z72_placement_init();
    z72_code_images_plan(); /* Before anything asks for a code image. */
    const z72_u32 count=z72_placement_count(Z72_HOST_SETUP);
    const z72_u32 *setup=(const z72_u32 *)Z72_SETUP_MENU;
    if (count && (setup[3]!=0x117d2e48u || setup[4]!=0x11810d08u || setup[5]!=0x8002au ||
        Z72_SWITCH_WORD(0x1180b848u+(Z72_MENU_EVENTS-1)*16)!=0x31au)) return 1;
    z72_placement_copy_stock(Z72_HOST_SETUP,menu.rows,menu.maps,
        (const z72_u32 (*)[7])0x117d2e48u,(const z72_u32 *)0x11810d08u,Z72_MENU_ROWS);
    for (z72_u32 i=0;i<count;++i) {
        struct z72_placed_row p=z72_placement_row(Z72_HOST_SETUP,i);
        const struct z72_feature_setup *s=p.setup;
        z72_menu_prepare_row(&menu,p.row,i,s->open,s->value());
        menu.rows[p.row][6]=p.id;
    }
    struct z72_menu_page initial={0};
    if (setup_switch_slot_busy() ||
        !z72_movie_menu_prepare(&initial) || !z72_playback_menu_prepare(z72_setup_menu_open,&initial) ||
        !z72_photo_menu_prepare(z72_setup_menu_open,&initial) ||
        !z72_custom_menu_prepare(z72_setup_menu_open,&initial) || !z72_playback_i_prepare() ||
        !z72_photo_af_prepare() || !z72_i_menu_prepare() || !z72_f2_prepare(&initial) || !z72_feature_labels_install()) return 1;
    if (count) {
        struct z72_menu_page p=z72_placement_bind(Z72_HOST_SETUP,menu.rows,menu.maps,Z72_MENU_EVENTS,z72_setup_menu_open);
        if (p.header) initial=p;
    }
    const struct z72_card_load_api *card_api=(const void *)api;
    if (api->size>=sizeof(*card_api) && card_api->format==Z72_CARD_LOAD_METRICS_V1)
        card_load_stats=card_api;
    if (initial.header) z72_setup_menu_publish_choice(initial.header,initial.callbacks);
    if (count) z72_menu_publish_rows(&menu,count);
    z72_playback_menu_publish();
    z72_playback_i_publish();
    z72_movie_menu_publish();
    z72_photo_menu_publish();
    z72_custom_menu_publish();
    z72_my_menu_install();
    z72_movie_ui_install();
    z72_photo_capture_hooks_install();
    z72_movie_dispatch_install();
    z72_features_install_hooks();
    z72_wifi_idle_install();
    z72_photo_af_publish();
    z72_i_menu_publish();
    z72_f2_install();
    z72_playback_publish();
    z72_graphics_publish();
    z72_card_peer_install();
    z72_user_settings_publish();
    z72_menu_input_install();
    z72_display_packets_install();
    if (has_live_keys) __atomic_store_n(&Z72_LIVE_KEY_SLOT,(z72_u32)dispatch_live_key,__ATOMIC_RELEASE);
    if (has_live_idle) {
        __atomic_store_n(&Z72_LIVE_IDLE_SLOT,(z72_u32)dispatch_live_idle,__ATOMIC_RELEASE);
        __atomic_store_n(&Z72_LIVE_IDLE_OTHER_SLOT,(z72_u32)dispatch_live_idle,__ATOMIC_RELEASE);
    }
    z72_live_update_hook_install(dispatch_live);
    z72_input_hook_install(dispatch_input);
    if (z72_host_detect()==Z72_HOST_R5) {
        static _Alignas(4) unsigned char descriptor[28];
        static z72_u32 control[8];
        const unsigned char *original=z72_native_task_template();
        if (original) z72_native_task_start(original,descriptor,control,negotiate_slave_wake,2);
    }
    return 0;
}
