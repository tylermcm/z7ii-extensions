/* SPDX-License-Identifier: MIT */
#ifndef Z72_NON_CPU_LENS_DATA_H
#define Z72_NON_CPU_LENS_DATA_H

#include "z72.h"

enum {
    Z72_LENS_SLOTS=20,
    Z72_LENS_FOCAL_LIMIT=40000, /* Tenths of a millimetre, through the native 4000 mm maximum. */
    Z72_LENS_NUMBER_PROPERTY=0x1233,
    Z72_LENS_FOCAL_PROPERTY=0x1234
};

int z72_lens_profiles_prepare(void);
void z72_lens_profiles_install(void);
void z72_lens_profiles_load(void);
void z72_lens_profiles_update(void);
z72_u32 z72_lens_focal(z72_u32 slot);
int z72_lens_save_focal(z72_u32 slot,z72_u32 focal);

#endif
