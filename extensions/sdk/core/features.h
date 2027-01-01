/* SPDX-License-Identifier: MIT */
#ifndef Z72_FEATURES_H
#define Z72_FEATURES_H

#include "feature_registry.h"
#include "menu.h"

#include "movie_timing.h"
#include "display_packets.h"

/* Reset is serialized by the menu task. Snapshot must not write settings;
 * restore is best-effort and must report failed persistence. COMMIT cannot fail
 * or write settings; it finalizes deferred runtime effects. The words cover DISP on both displays. */
enum z72_reset_phase { Z72_RESET_SNAPSHOT, Z72_RESET_APPLY, Z72_RESET_RESTORE, Z72_RESET_COMMIT };
enum { Z72_RESET_WORDS=14 };
struct z72_services;
struct z72_playback_client;
struct z72_f2_action;
struct z72_photo_af_area;
struct z72_subject_af_detector;
struct z72_i_menu_client;
struct z72_photo_i_client;
struct z72_photo_capture_events;
struct z72_menu_input_client;
struct setup_switch_menu;
struct z72_movie_options;
struct z72_diagnostics_source;
struct z72_delete_observer;
struct z72_menu_dynamic_text;
struct extension_settings_profile;
struct z72_menu_page {
    const z72_u32 *header,*callbacks;
};
enum z72_menu_group { Z72_SETUP_GROUP, Z72_MOVIE_GROUP, Z72_PLAYBACK_GROUP, Z72_PLAYBACK_TOP_GROUP, Z72_PHOTO_GROUP,
                      Z72_SETUP_BOTTOM_GROUP, Z72_MOVIE_BOTTOM_GROUP, Z72_MOVIE_AF_GROUP };
typedef z72_u32 (*z72_open_setup_choice)(const z72_u32 *header,const z72_u32 *callbacks);
typedef void (*z72_card_peer_handler)(z72_u32 event,z72_u32 packet);

struct z72_feature_setup {
    enum z72_menu_group group;
    const unsigned short *labels[4]; /* English, Simplified Chinese, Traditional Chinese, optional Korean title. */
    const unsigned char *label_styles; /* One native style per setup label; zero uses the menu default. */
    const struct z72_menu_font *menu_font; /* Optional Chinese face for selected labels. */
    z72_u32 label_count; /* Multi-label pages provide their whole block, including the title. */
    const unsigned short *(*label)(z72_u32 language,z72_u32 offset);
    z72_menu_callback open;
    z72_u32 (*value)(void);
    struct z72_menu_page (*bind_page)(z72_u32 first_label,z72_open_setup_choice open);
    const struct z72_movie_options *options;
    const struct setup_switch_menu *(*prepare)(z72_u32 text,z72_u32 *status,z72_u32 row,
                                                z72_open_setup_choice open);
    /* Publish right-column text and return its native slot, or zero to use value(). */
    z72_u32 (*value_text_slot)(void);
    z72_u32 help; /* Optional nonzero help label offset within the feature's label block. */
    int (*visible)(void); /* Optional row visibility, fixed for this boot. */
    /* Optional movie row for a photo page. Reuse the same setup for shared
     * settings or supply separate open/value callbacks for per-mode settings. */
    const struct z72_feature_setup *movie;
    const unsigned short *help_text[3]; /* Appended help label: English, Simplified and Traditional Chinese. */
    z72_u32 (*changed)(void); /* Optional: nonzero shows Nikon's asterisk on the item code in Custom Settings. */
};

struct z72_icon_resource {
    z72_u32 flags,bytes,reserved[2];
    const unsigned char *data;
};

/* A feature extending a stock page can request text and icon IDs without
 * adding a row to a shared root. IDs are bound before prepare_hooks. */
struct z72_menu_resources {
    z72_u32 labels,icons;
    const unsigned short *(*label)(z72_u32 language,z72_u32 offset);
    const struct z72_icon_resource *images;
    void (*bind)(z72_u32 first_label,z72_u32 first_icon); /* Optional for dynamic text and font resources. */
    const struct z72_menu_font *menu_font; /* For features extending only a stock page. */
    struct z72_menu_dynamic_text *dynamic;
    /* Optional: a feature that widens a stock Custom Settings item supplies
     * the item's right-column ASCII text, shown in its own dynamic text slot
     * (zero keeps Nikon's value). See stock_value.h. */
    z72_u32 stock_control,stock_slot;
    const char *(*stock_value)(void);
    z72_u32 help; /* Optional nonzero offset of the first help label. Help labels end the block. */
};

struct z72_feature {
    void (*register_services)(struct z72_services *services);
    /* Prepare checks native slots and initializes private buffers without publishing callbacks. */
    int (*prepare_hooks)(void);
    void (*install_hooks)(void);
    void (*load_settings)(void);
    void (*observe_input)(z72_u32 packet); /* Input task, before the stock handler. */
    int (*consume_photo_direction)(z72_u32 button); /* Logical direction after f2 assignment. */
    void (*observe_raw_input)(z72_u32 packet); /* Physical packet before F2 remapping. */
    int (*consume_shutter)(z72_u32 callback); /* Physical edge claimed before observers and native dispatch. */
    void (*observe_shutter)(z72_u32 callback); /* Native shutter input task, before dispatch. */
    void (*before_display_packet)(enum z72_display_channel channel,void *message);
    void (*observe_display_frame)(z72_u32 route,z72_u32 frame); /* Borrowed for this callback only. */
    int (*consume_secondary_packet)(const void *message); /* Only a feature-owned request. */
    void (*after_secondary_packet)(z72_u32 command,z72_u32 result);
    void (*before_card_peer)(z72_u32 event,z72_u32 packet); /* Card task, before native dispatch/ACK. */
    void (*update_live)(void);             /* GUI task, before the stock live pass. */
    void (*after_live)(void);              /* GUI task, after the native live pass. */
    void (*movie_ui)(z72_u32 events,void (*next)(z72_u32)); /* Optional movie destination override. */
    void (*after_movie_ui)(void);
    int (*owns_movie_capture)(void);
    void (*before_mux_header)(z72_u32 context);
    const struct z72_menu_resources *resources;
    const struct z72_playback_client *playback;
    void (*before_playback)(void); /* Snapshot settings once per image-control request. */
    const struct z72_playback_i_menu *playback_i;
    z72_u32 (*handle_draw)(volatile z72_u32 *message); /* Nonzero after completing a graphics request. */
    const struct z72_movie_timing *movie_timing;
    const struct z72_feature_setup *setup;
    const struct z72_photo_af_area *photo_af; /* Zero-target terminated list. */
    const struct z72_subject_af_detector *subject_af;
    int (*consume_live_key)(z72_u32 key,z72_u32 *result); /* If handled, return nonzero and supply the native handler result. */
    void (*update_i_layout)(void); /* GUI task after opening or updating the photo or movie i menu. */
    const struct z72_i_menu_client *movie_i;
    const struct z72_f2_action *f2; /* Photo f2 custom-control assignment. */
    z72_u32 (*layout_draw)(volatile z72_u32 *message); /* Stock LCD layout, after feature-owned drawing. */
    z72_u32 (*draw_content)(volatile z72_u32 *message); /* After LCD layout, before native completion. */
    const struct z72_photo_i_client *photo_i;
    void (*before_live_idle)(void);        /* GUI task, before the native idle pass. */
    void (*after_live_idle)(void);         /* GUI task, after the native idle pass. */
    int (*filter_shutter)(z72_u32 callback,z72_u32 index); /* After physical-edge observers. */
    int (*owns_photo_capture)(void);
    int (*owns_photo_sound)(void); /* Supplies its own confirmed photo notices. */
    void (*play_photo_sound)(void); /* One notice per confirmed photo, including RAW+JPEG. */
    int (*show_capture_review)(void); /* Nonzero after completing a native display transition. */
    const struct z72_photo_capture_events *photo_events;
    void (*route_card_peer)(z72_u32 event,z72_u32 packet,z72_card_peer_handler native);
    const struct z72_menu_input_client *menu_input;
    int (*queue_live_draw)(void);          /* Add a dirty widget to the stock photo draw. */
    int (*finish_live_draw)(int drawn);    /* Release temporary painters before the next draw. */
    const struct z72_diagnostics_source *diagnostics;
    int (*holds_wifi)(void); /* Defer only the native idle timeout. */
    z72_u32 (*photo_status_icon)(void); /* Bound bitmap ID while enabled, otherwise zero. */
    /* The same, on the left. One feature at a time. Its bitmap is 36 x 36 pixels for the
     * rear screen, but Z72_PHOTO_STATUS_BAR_WIDTH x 36 for the viewfinder (Z72_EVF_OUTPUT). */
    z72_u32 (*photo_status_left_icon)(z72_u32 output);
    z72_u32 (*movie_status_icon)(void);
    const struct extension_settings_profile *settings_profiles; /* File-terminated list for native U modes. */
    const struct z72_delete_observer *deletes; /* Stock photo deletions, see delete_hooks.h. */
    int (*reset_custom)(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS]); /* Reset custom settings. */
};

extern __attribute__((visibility("hidden"))) const unsigned short z72_feature_start_order[Z72_FEATURE_COUNT];

/* Registration finishes before any hook checks. Slots stay fixed for My Menu. */
extern __attribute__((visibility("hidden"))) const struct z72_feature *
    z72_feature_registry[Z72_FEATURE_COUNT];

static inline const struct z72_feature_setup *z72_feature_visible_menu(z72_u32 index)
{
    const struct z72_feature_setup *setup=z72_feature_registry[index]->setup;
    return setup && (!setup->visible || setup->visible()) ? setup : 0;
}

int z72_features_prepare_hooks(void);
void z72_features_install_hooks(void);
void z72_card_peer_install(void);
int z72_card_peer_active(void);
int z72_photo_capture_owned(const struct z72_feature *except);
int z72_photo_sound_owned(void);
void z72_photo_sound_notify(void);
int z72_features_show_capture_review(void);
void z72_features_load_settings(void);
void z72_features_observe_input(z72_u32 packet);
void z72_features_update_live(void);
void z72_features_after_live(void);
int z72_custom_reset_run(void);
z72_u32 z72_feature_label_count(z72_u32 index);
z72_u32 z72_feature_help_offset(z72_u32 index);
const unsigned short *z72_feature_setup_label(z72_u32 index,z72_u32 language,z72_u32 offset);
__attribute__((visibility("hidden"))) z72_u32 z72_setup_menu_open(const z72_u32 *header,const z72_u32 *callbacks);
void z72_setup_menu_refresh_status(const struct z72_feature_setup *setup);
z72_u32 z72_setup_menu_show_child(const z72_u32 *previous,const z72_u32 *header,const z72_u32 *callbacks);
z72_u32 z72_setup_menu_try_child(const z72_u32 *previous,const z72_u32 *header,const z72_u32 *callbacks);
#endif
