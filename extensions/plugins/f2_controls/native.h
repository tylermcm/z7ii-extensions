/* SPDX-License-Identifier: MIT */
#ifndef Z72_F2_NATIVE_CONTROLS_H
#define Z72_F2_NATIVE_CONTROLS_H
#include "f2_menu.h"

enum {
    Z72_FN_ROLE_MASK=0x7f, Z72_FN_ARGUMENT_SHIFT=7, Z72_FN_FIELD_BITS=10,
    Z72_FN_SYNC=0x13, Z72_FN_MY_MENU=0x14, Z72_FN_MY_MENU_TOP=0x15, Z72_FN_PLAYBACK=0x16,
    Z72_FN_RATING=0x17, Z72_FN_PROTECT=0x18, Z72_FN_ZOOM=0x19,
    Z72_FN_PACKET_WORDS=0x174/4
};
static inline int z72_fn_image_role(z72_u32 role)
{
    return role==Z72_FN_RATING || role==Z72_FN_PROTECT;
}
extern __attribute__((visibility("hidden"))) const struct z72_f2_action z72_fn_action;
extern const struct z72_f2_stock_menu z72_fn_menu;
void z72_fn_load(void);
void z72_fn_update(void);
int z72_fn_ready(void);
z72_u32 z72_fn_borrowed(void);
z72_u32 z72_fn_dial_borrowed(z72_u32 borrowed);
z72_u32 z72_fn_menu_switches(z72_u32 packet);
#endif
