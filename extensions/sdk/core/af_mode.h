/* SPDX-License-Identifier: MIT */
#ifndef Z72_AF_MODE_H
#define Z72_AF_MODE_H
#include "z72.h"

/* C 1.70 has independent settings for the two positions of the live-view
 * selector. Pin a bank for each operation, including any rollback. */
enum { Z72_AF_PHOTO, Z72_AF_MOVIE, Z72_AF_SWITCHING };
enum { Z72_AF_SINGLE=1, Z72_AF_CONTINUOUS=2, Z72_AF_FULL_TIME=4 };
enum { Z72_SUBJECT_AF_WIDE=4, Z72_SUBJECT_AF_AUTO=6, Z72_SUBJECT_AF_BACKING=1 };

static inline z72_u32 z72_af_read(z72_u32 id)
{
    return ((z72_u32 (*)(z72_u32))0x1063c7d5u)(id);
}

int z72_c_photo_settings(void);

static inline z72_u32 z72_af_selector(void)
{
    return *(const volatile z72_u32 *)0xb25519b8u;
}

static inline z72_u32 z72_af_bank(void)
{
    /* The GUI and the property worker can switch on different frames. */
    z72_u32 mode=z72_af_selector();
    if (mode>Z72_AF_MOVIE || z72_af_read(0x168cu)!=mode || z72_af_selector()!=mode)
        return Z72_AF_SWITCHING;
    return mode;
}

static inline z72_u32 z72_af_focus(z72_u32 bank)
{
    return bank>Z72_AF_MOVIE ? 0 : z72_af_read(bank ? 0xc29u : 0x56bu);
}

static inline z72_u32 z72_af_area_property(z72_u32 bank) { return bank ? 0xc2au : 0x56cu; }
static inline z72_u32 z72_af_subject_property(z72_u32 bank,z72_u32 area)
{
    return (bank ? 0xc3bu : 0x58au)+(area==Z72_SUBJECT_AF_AUTO);
}

static inline z72_u32 z72_af_area(z72_u32 bank)
{
    return bank>Z72_AF_MOVIE ? 0 : z72_af_read(z72_af_area_property(bank));
}

static inline z72_u32 z72_af_subject(z72_u32 bank,z72_u32 area)
{
    return bank>Z72_AF_MOVIE ? 0 : z72_af_read(z72_af_subject_property(bank,area));
}

static inline int z72_af_write(z72_u32 id,z72_u32 value)
{
    if (z72_af_read(id)!=value) ((void (*)(z72_u32,z72_u32))0x1063c7e1u)(id,value);
    return z72_af_read(id)==value;
}

static inline int z72_af_continuous(z72_u32 bank,z72_u32 focus)
{
    return (bank<=Z72_AF_MOVIE && focus==Z72_AF_CONTINUOUS) ||
           (bank==Z72_AF_MOVIE && focus==Z72_AF_FULL_TIME);
}

static inline int z72_af_supported(z72_u32 bank,z72_u32 focus)
{
    return (bank<=Z72_AF_MOVIE && focus==Z72_AF_SINGLE) || z72_af_continuous(bank,focus);
}

static inline int z72_af_available(z72_u32 bank)
{
    return z72_af_supported(bank,z72_af_focus(bank));
}

static inline void z72_af_set_native(z72_u32 bank,z72_u32 value)
{
    ((void (*)(z72_u32))(bank ? 0x10601c01u : 0x10601c37u))(value);
}
#endif
