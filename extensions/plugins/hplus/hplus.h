/* SPDX-License-Identifier: MIT */
#ifndef Z72_HPLUS_H
#define Z72_HPLUS_H
#include "z72.h"

int hplus_install(void);
/* C 1.70 resolves Auto to the actual shutter before choosing an interval. */
enum hplus_shutter_type { HPLUS_MECHANICAL, HPLUS_FRONT_CURTAIN, HPLUS_SILENT, HPLUS_TYPES };
int hplus_enabled(z72_u32 type);
void hplus_shutter(z72_u32 event);

/* Shared by the silent boost (capture.c) and the one for the mechanical and
 * front-curtain shutter (mechanical.c). The camera's shutter picks one of them. */
int hplus_burst(void);
void hplus_record(z72_u32 type,z72_u32 stock,z72_u32 target);
extern const struct z72_diagnostics_source hplus_diagnostics;

/* turns.c. on: the next picture is boosted. */
int hplus_turns_install(void);
void hplus_new_press(void);
void hplus_turns(z72_u32 on);
int hplus_boosted(void);
int hplus_room(void);

z72_u32 mechanical_hplus_interval(z72_u32 caller,z72_u32 rate,z72_u32 depth,z72_u32 stock);

static inline z72_u32 micros(void)
{
    unsigned long long stamp;
    ((void (*)(unsigned long long *))0x103a30f1u)(&stamp);
    return (z72_u32)stamp;
}
#endif
