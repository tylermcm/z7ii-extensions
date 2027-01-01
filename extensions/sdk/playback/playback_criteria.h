/* SPDX-License-Identifier: MIT */
#ifndef Z72_FILTER_CRITERIA_H
#define Z72_FILTER_CRITERIA_H
#include "dcim_date.h"

enum {
    RATING_ALL=0x7f,
    Z72_FILTER_ENABLED=1, Z72_PROTECTION_SHIFT=1, Z72_MEDIA_SHIFT=3,
    Z72_RATING_SHIFT=5, Z72_DATE_SHIFT=12
};

static inline z72_u32 z72_playback_filter_valid(z72_u32 value)
{
    if ((value>>28) || (value&(1u<<Z72_RATING_SHIFT)) ||
        ((value>>Z72_PROTECTION_SHIFT)&3)==3 || ((value>>Z72_MEDIA_SHIFT)&3)==3)
        return 0;
    return dcim_date_valid(value>>Z72_DATE_SHIFT);
}

#endif
