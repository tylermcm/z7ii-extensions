/* SPDX-License-Identifier: MIT. Runtime composition only; no Nikon image bytes. */
#ifndef Z72_NATIVE_CODE_IMAGES_H
#define Z72_NATIVE_CODE_IMAGES_H
#include "features.h"
/* Composed a15+/d15+ code images: all 60 are built at start-up, but only the
 * codes the placement table uses are registered. Each picture added to the
 * native image table counts against a live view limit: C 1.70 froze after an
 * i-menu AF-area change at 5733 entries and ran at 5701. The code images sit
 * after every feature's and value picture's images. */
#define Z72_CODE_GENERATED 60u
int z72_code_images_prepare(void);
/* After z72_placement_init(): number of registered code images. */
z72_u32 z72_code_images_plan(void);
/* Most code images the placement policy can register, known at start-up. */
z72_u32 z72_code_images_reserve(void);
void z72_code_images_set_base(z72_u32 first_icon);
void z72_code_images_install(struct z72_icon_resource *atlas);
z72_u32 z72_code_image(z72_u32 host,z72_u32 number,z72_u32 changed);
/* Bounded 36x36 grayscale PNG codec, also exercised with synthetic fixtures. */
int z72_code_decode(const unsigned char *png,z72_u32 bytes,unsigned char out[1296]);
void z72_code_encode(const unsigned char pixels[1296],unsigned char png[1400]);
#endif
