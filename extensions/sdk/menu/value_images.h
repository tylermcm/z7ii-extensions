/* SPDX-License-Identifier: MIT */
#ifndef Z72_VALUE_IMAGES_H
#define Z72_VALUE_IMAGES_H
#include "z72.h"

/* Nikon's own value images for the right-hand value column (C 1.70).
 *
 * A row with word 4 = 0x1001 shows word 5 as an image ID: the list builds the
 * row's value widget with image kind 0, and the image comes from Nikon's
 * image table (grayscale masks, 72x36 or 36x36, drawn in the row's value
 * color). These are the same pictures Nikon uses for its own settings, so a
 * module value drawn this way matches Nikon's lettering and margin, unlike
 * the fixed 20 px text slot (0x10636a07 with font 2).
 *
 * Only values with an exact Nikon picture are listed. The pictures are not
 * translated; every one here reads the same in every menu language. */
enum {
    Z72_VALUE_KIND_IMAGE=0x1001u,
    Z72_VALUE_AUTO=0xcbu,
    Z72_VALUE_OFF=0xd1u,
    Z72_VALUE_ON=0xd2u,
    Z72_VALUE_NONE=0xd7u,       /* "--" */
    Z72_VALUE_10=0xeau,
    Z72_VALUE_13=0xf6u,
    Z72_VALUE_16=0xfcu,
    Z72_VALUE_20=0x106u,
    Z72_VALUE_HALF_SECOND=0xfebu, /* "0.5s" */
    Z72_VALUE_1S=0x103u,
    Z72_VALUE_2S=0x116u,
    Z72_VALUE_3S=0x120u,
    Z72_VALUE_5S=0x12fu,
    Z72_VALUE_10S=0xefu,
    Z72_VALUE_30S=0x11au,
    Z72_VALUE_1M=0x104u,
    Z72_VALUE_5M=0x130u,
    Z72_VALUE_FULL=0xcdu,
    Z72_VALUE_HALF=0x15du,      /* "1/2" */
    Z72_VALUE_THIRD=0x166u,     /* "1/3" */
    Z72_VALUE_SKIP=0x12ecu,
    Z72_VALUE_JPEG=0x337u,
    Z72_VALUE_RAW_JPEG=0x338u,  /* "RAW+J" */
    Z72_VALUE_50_PERCENT=0x130cu,
    Z72_VALUE_100_PERCENT=0x32au
};

/* Single digits 0-9; 0 for anything else. */
static inline z72_u32 z72_value_digit(z72_u32 n)
{
    static const unsigned short digits[]={0xe8,0xe9,0x105,0x117,0x121,0x128,0x131,0x136,0x138,0x13e};
    return n<10u ? digits[n] : 0;
}

/* Point a list row at a Nikon value image. */
static inline void z72_value_image(z72_u32 *row,z72_u32 id)
{
    row[4]=Z72_VALUE_KIND_IMAGE;
    row[5]=id;
}
#endif
