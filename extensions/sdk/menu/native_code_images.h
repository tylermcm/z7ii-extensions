/* SPDX-License-Identifier: MIT. Runtime composition only; no Nikon image bytes. */
#ifndef Z72_NATIVE_CODE_IMAGES_H
#define Z72_NATIVE_CODE_IMAGES_H
#include "features.h"
/* Composed a15+/d15+ code images: all 60 are built at start-up, but one takes
 * a place in the native image table only when it is first shown, and keeps it
 * until power-off. Each place counts against a live view limit: C 1.70 froze
 * after an i-menu AF-area change at 5733 entries and ran at 5701. The places
 * sit after every feature's and value picture's images. */
#define Z72_CODE_GENERATED 60u
/* After z72_code_images_reserve(): zero without a place for every code of the
 * placement policy. The extension rows then stay out of Custom Settings. */
int z72_code_images_prepare(void);
/* After z72_placement_init(): number of places in the image table. */
z72_u32 z72_code_images_plan(void);
/* Start-up: take places for the codes of the placement policy out of the free ones. */
z72_u32 z72_code_images_reserve(z72_u32 room);
void z72_code_images_set_base(z72_u32 first_icon);
void z72_code_images_install(struct z72_icon_resource *atlas);
/* Whether a code can be shown, without taking a place. */
int z72_code_known(z72_u32 host,z72_u32 number);
/* Whether a composed code may have to manage with one picture, plain or changed. */
int z72_code_single(z72_u32 host,z72_u32 number);
/* Menu task: the image to draw now. Once the places are used up, a code keeps
 * the picture it has, so only its asterisk can be out of date. */
z72_u32 z72_code_image(z72_u32 host,z72_u32 number,z72_u32 changed);
/* Bounded 36x36 grayscale PNG codec, also exercised with synthetic fixtures. */
int z72_code_decode(const unsigned char *png,z72_u32 bytes,unsigned char out[1296]);
void z72_code_encode(const unsigned char pixels[1296],unsigned char png[1400]);
#endif
