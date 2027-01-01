/* SPDX-License-Identifier: MIT */
#ifndef Z72_MODULES_H
#define Z72_MODULES_H

#include "z72.h"
#include "feature_registry.h"
#include "module_ids.h"

#define z72_feature_active(name) z72_feature_registered(Z72_INDEX_##name)
int z72_feature_registered(z72_u32 index);
int z72_module_available_next_boot(z72_u32 row);

void z72_modules_register(void);
const unsigned short *z72_module_label(z72_u32 row,z72_u32 language);
int z72_module_enabled_next_boot(z72_u32 row);
int z72_module_toggle_next_boot(z72_u32 row);
int z72_modules_set_all_next_boot(int enabled);

#endif
