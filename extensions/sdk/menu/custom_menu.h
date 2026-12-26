/* SPDX-License-Identifier: MIT. Independent C 1.70 Custom Settings host. */
#ifndef Z72_CUSTOM_MENU_H
#define Z72_CUSTOM_MENU_H
#include "features.h"
void z72_custom_menu_probe(void);
int z72_custom_menu_available(void);
int z72_custom_menu_prepare(z72_open_setup_choice open,struct z72_menu_page *first);
void z72_custom_menu_publish(void);
/* A stock item's module value changed: rebuild-ready row words (stock_value.h). */
void z72_custom_menu_stock_values(void);
#endif
