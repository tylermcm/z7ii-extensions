/* SPDX-License-Identifier: MIT */
#ifndef Z72_FULL_MASTER_H
#define Z72_FULL_MASTER_H
#include <stdint.h>
int full_available(const char *filename);
int full_prepare(const char *filename,uint32_t hash,uint32_t slot);
void full_finish(int saved);
void full_enable(uint32_t slot);
int full_pause_base(uint32_t slot);
void full_load_release(void);
void full_update_release(void);
int full_guard_shutter(uint32_t callback);
int full_grading(void);
unsigned full_raw_status(void);
#endif
