/* SPDX-License-Identifier: MIT */
#ifndef Z72_VALUE_PICTURES_H
#define Z72_VALUE_PICTURES_H
#include "z72.h"
#include "value_picture_codec.h"

struct z72_picture_source { unsigned short image,bytes; z72_u32 hash; };
#include "value_picture_recipes.h"

/* Value pictures Nikon has no picture for ("0.3s", "25%", "SW1" ...),
 * composed at start-up from whole letters of Nikon's own value pictures
 * (see tools/make_value_pictures.py) and registered as menu images after
 * the features' own. Use with z72_value_image(); zero means the picture
 * could not be made (a source picture differs from C 1.70) and the caller
 * keeps its text-slot value. */
z72_u32 z72_value_picture_id(enum z72_value_picture picture);

/* Start-up: compose the pictures and bind their image IDs from first_icon. */
void z72_value_pictures_bind(z72_u32 first_icon);
extern __attribute__((visibility("hidden"))) const struct z72_menu_resources z72_value_picture_resources;
#endif
