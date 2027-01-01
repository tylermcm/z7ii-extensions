/* SPDX-License-Identifier: MIT */
#include "extension_settings.h"

/* Manual import and the current merge do not depend on the idle scanner. */
static u32 auto_import;

static int auto_valid(u32 value) { return value<=1; }
static struct extension_settings_file auto_config=Z72_EXTENSION_SETTINGS("MRGIMP",0x31494d50u,auto_valid);

int merge_auto_import_enabled(void) { return LOAD(auto_import)!=0; }

int merge_auto_import_save(u32 enabled)
{
    if (enabled==LOAD(auto_import)) return 1;
    if (!extension_settings_save(&auto_config,enabled)) return 0;
    STORE(auto_import,enabled);
    if (enabled) merge_import_wake();
    return 1;
}
