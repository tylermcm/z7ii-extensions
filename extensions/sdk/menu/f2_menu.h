/* SPDX-License-Identifier: MIT */
#ifndef Z72_F2_MENU_H
#define Z72_F2_MENU_H
#include "features.h"
enum {
    Z72_F2_NATIVE_BUTTONS=5,
    Z72_F2_PLAY_BUTTON=Z72_F2_NATIVE_BUTTONS,
    Z72_F2_RELEASE_BUTTON, Z72_F2_DELETE_BUTTON,
    Z72_F2_UP_BUTTON, Z72_F2_DOWN_BUTTON, Z72_F2_LEFT_BUTTON, Z72_F2_RIGHT_BUTTON,
    Z72_F2_OK_BUTTON, Z72_F2_BUTTONS,
    Z72_F2_LEGACY_EXTRA_BUTTONS=Z72_F2_UP_BUTTON-Z72_F2_NATIVE_BUTTONS,
    Z72_F2_NAV_BUTTONS=Z72_F2_BUTTONS-Z72_F2_UP_BUTTON,
    Z72_F2_EXTRA_BUTTONS=Z72_F2_BUTTONS-Z72_F2_NATIVE_BUTTONS,
    Z72_F2_STOCK_ROWS=46 /* Includes both group headings. */
};
struct z72_f2_action {
    z72_u32 title;
    struct z72_menu_page (*prepare_choice)(void);
    z72_menu_callback open;
    z72_u32 (*target)(z72_u32 button); /* Zero is unassigned. */
    int (*save)(z72_u32 button,z72_u32 target);
    z72_u32 (*icon)(z72_u32 target);
    z72_u32 (*name)(z72_u32 target);
    const struct z72_f2_action *next;
    z72_u32 buttons; /* Zero means all registered buttons. */
    z72_u32 direction; /* Z72_F2_{UP,DOWN,LEFT,RIGHT}_BUTTON, or zero. */
};
struct z72_f2_directions {
    z72_u32 consumed,held,previous; /* Source button bits, then logical destination bits. */
};
struct z72_f2_picture_patch {
    z72_u32 icon;
    unsigned short x,y,width,height;
};
struct z72_f2_stock_choice {
    const z72_u32 *row;
    z72_u32 value; /* Zero marks a heading. */
    z72_u32 (*open)(z72_u32 button,z72_u32 value);
};
struct z72_f2_stock_menu {
    const struct z72_f2_action *action;
    struct z72_f2_stock_choice (*choice)(z72_u32 button,z72_u32 row);
    z72_u32 (*index)(z72_u32 value);
    int (*ready)(void);
};
struct z72_f2_extra_controls {
    z72_u32 title[Z72_F2_EXTRA_BUTTONS], factory_label, dial_label, overflow_label;
    z72_u32 factory_icon[Z72_F2_EXTRA_BUTTONS];
    z72_u32 button_icon[Z72_F2_EXTRA_BUTTONS];
    struct z72_f2_picture_patch rear_cover,rear_highlight[Z72_F2_EXTRA_BUTTONS];
    const struct z72_f2_stock_menu *stock;
    const struct z72_f2_action *legacy_playback;
    z72_u32 (*route)(z72_u32 packet,z72_u32 a,z72_u32 b,z72_u32 c,const struct z72_f2_directions *directions);
    void (*observe)(z72_u32 packet);
};
enum { Z72_G2_ROOT=0xb2bbc174u, Z72_G2_CONTROLS=6 };
void z72_control_grid_layout(z72_u32 layout[4],z72_u32 widgets[][8],z72_u32 source,z72_u32 count);
void z72_control_grid_keys(const z72_u32 *page,z72_u32 first);
void z72_control_grid_picture(const z72_u32 *page,z72_u32 row,z72_u32 label);
void z72_g2_grid_text(const z72_u32 *page);
const struct z72_f2_extra_controls *z72_control_grid_buttons(void);
void z72_control_grid_bind(const struct z72_f2_extra_controls *controls,int photo);
enum { Z72_AF_AREA_LABEL=0x22a };
__attribute__((visibility("hidden"))) const unsigned short *z72_af_cycle_label(z72_u32 language,z72_u32 offset);
void z72_f2_observe_input(z72_u32 packet);
z72_u32 z72_f2_route_input(z72_u32 packet,z72_u32 a,z72_u32 b,z72_u32 c);
int z72_f2_has_assignment(z72_u32 button);
void z72_f2_add_right(z72_u32 events[][4],z72_u32 count,z72_u32 callback,z72_u32 destination);
int z72_f2_prepare(struct z72_menu_page *initial);
void z72_f2_install(void);
z72_u32 z72_f2_current_button(void);
z72_u32 z72_f2_native_assignment(z72_u32 button);
int z72_f2_photo_view(void); /* Shooting app state independent of monitor routing. */
int z72_f2_photo_view_or_review(void); /* Also while a new picture is shown. */
int z72_f2_photo_context(void);
int z72_f2_pressed(z72_u32 packet,z72_u32 button);
int z72_f2_held(z72_u32 packet,z72_u32 button);
int z72_f2_was_held(z72_u32 packet,z72_u32 button);
int z72_f2_released(z72_u32 packet,z72_u32 button);
void z72_f2_clear_key(z72_u32 *packet,z72_u32 button);
void z72_f2_project_directions(z72_u32 *packet,const struct z72_f2_directions *directions);
z72_u32 z72_f2_active_target(const struct z72_f2_action *action,z72_u32 button);
void z72_f2_stock_option_done(z72_u32 button);
int z72_f2_assign(const struct z72_f2_action *action,z72_u32 button,z72_u32 target,
                  z72_u32 a,z72_u32 b,z72_u32 c,z72_u32 d);
#endif
