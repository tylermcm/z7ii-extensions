/* SPDX-License-Identifier: MIT */
#ifndef Z72_DIGITAL_TELECONVERTER_H
#define Z72_DIGITAL_TELECONVERTER_H
#include "extension_settings.h"
#include "f2_menu.h"

enum { TELE_OFF, TELE_1_4, TELE_2_0, TELE_CHOICES };
/* Button roles. Each acts once per press; none needs to be held. */
enum { TELE_TOGGLE_1_4, TELE_TOGGLE_2_0, TELE_STEP, TELE_ROLES };

int tele_supported(void); /* Cropping needs the second processor, so host r5. */
z72_u32 tele_choice(void);
void tele_apply(z72_u32 choice);
z72_u32 tele_button(z72_u32 role,z72_u32 button);
z72_u32 tele_status_icon(z72_u32 output); /* Bound picture for live view on this display, or zero. */
int tele_save_button(z72_u32 role,z72_u32 button,z72_u32 assigned);

void tele_load(void);
void tele_input(z72_u32 packet);
void tele_update(void);

/* The factor chosen with a button, kept for the next start. All on the GUI task. */
void tele_last_load(void);
z72_u32 tele_last_restore(z72_u32 saved); /* The factor to use in place of the saved one. */
void tele_last_pressed(z72_u32 factor);
void tele_last_forget(void); /* The menu has saved another choice. */
void tele_last_update(void);

extern __attribute__((visibility("hidden"))) struct z72_f2_action tele_actions[TELE_ROLES];
extern __attribute__((visibility("hidden"))) const struct z72_menu_resources tele_resources;
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup tele_menu;
extern __attribute__((visibility("hidden"))) const struct extension_settings_profile tele_profiles[];
#endif
