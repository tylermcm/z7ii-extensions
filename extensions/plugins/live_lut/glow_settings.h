/* SPDX-License-Identifier: MIT */
#ifndef Z72_GLOW_SETTINGS_H
#define Z72_GLOW_SETTINGS_H

enum { GLOW_OFF,GLOW_BLACK,GLOW_WHITE };
enum { GLOW_WEAK=1,GLOW_MEDIUM,GLOW_STRONG };
struct glow_settings { unsigned mode,strength; };

/* Bits 24–25 of the JPEG settings word belong to the grain workers. */
enum { GLOW_MODE_SHIFT=26,GLOW_STRENGTH_SHIFT=28 };

static inline struct glow_settings glow_unpack(unsigned word)
{
    unsigned mode=(word>>GLOW_MODE_SHIFT)&3u;
    unsigned strength=(word>>GLOW_STRENGTH_SHIFT)&3u;
    return (struct glow_settings){mode<=GLOW_WHITE ? mode : GLOW_OFF,
                                  strength ? strength : GLOW_MEDIUM};
}
#endif
