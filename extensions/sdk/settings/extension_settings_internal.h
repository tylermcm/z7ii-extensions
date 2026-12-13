/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_SETTINGS_INTERNAL_H
#define Z72_EXTENSION_SETTINGS_INTERNAL_H

#include "extension_settings.h"

enum { Z72_SETTINGS_RECORD_WORDS=32, Z72_SETTINGS_USER_SLOTS=3 };

int extension_settings_record_valid(const struct extension_settings_file *settings,
                                    const z72_u32 *words,z72_u32 count,extension_record_valid valid);
/* Slot zero is the ordinary settings directory. Slots 1–3 are subdirectories. */
int extension_settings_slot_exists(z72_u32 slot);
int extension_settings_clear_slot(z72_u32 slot);
z72_u32 extension_settings_read_slot(struct extension_settings_file *settings,z72_u32 *words,
                                     z72_u32 capacity,extension_record_valid valid,z72_u32 slot);
int extension_settings_write_slot(const struct extension_settings_file *settings,const z72_u32 *words,
                                  z72_u32 count,extension_record_valid valid,z72_u32 slot);

/* Return -1 for files without a profile, or the save result for owned files. */
typedef int (*extension_settings_save_route)(const struct extension_settings_file *settings,
                                            const z72_u32 *words,z72_u32 count,extension_record_valid valid);
void extension_settings_route_saves(extension_settings_save_route route);

#endif
