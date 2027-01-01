/* SPDX-License-Identifier: MIT */
#ifndef Z72_DEV_PAIR_H
#define Z72_DEV_PAIR_H

#include "z72.h"

enum { Z72_PAIR_HEADER=16u, Z72_PAIR_PATH_BYTES=23u };
enum { Z72_DEV_BOOT_STATUS=4, Z72_DEV_SELECT, Z72_DEV_ROLLBACK };
enum { Z72_DEV_RELEASE_STATUS=9, Z72_DEV_RELEASE_INSTALL, Z72_DEV_RELEASE_REMOVE,
       Z72_DEV_RELEASE_RESTART, Z72_DEV_RELEASE_CLEAN };
enum { Z72_DEV_RELEASE_LEGACY=0xffffffffu };

struct z72_dev_pair {
    char path[Z72_PAIR_PATH_BYTES];
    z72_u32 id,main_bytes,slave_bytes;
};

void z72_dev_boot_init(z72_u32 slot);
int z72_dev_take_trial(struct z72_dev_pair *pair);
z72_u32 z72_dev_release_at_boot(void);
char z72_dev_release_drive(void);
int z72_dev_open_release(z72_u32 id,struct z72_dev_pair *pair);
int z72_dev_release_control(z72_u32 action,z72_u32 expected,z72_u32 id,z72_u32 *status);
void z72_dev_boot_result(z72_u32 trial, z72_u32 active, z72_u32 result);
void z72_dev_usb_start(const void *fallback_rows);
int z72_dev_mode_enabled(void);
int z72_dev_mode_save(z72_u32 value);
int z72_dev_usb_active(void);
void z72_dev_menu_install(const void *fallback_rows);
int z72_dev_boot_control(z72_u32 action,z72_u32 id,z72_u32 *status);

#endif
