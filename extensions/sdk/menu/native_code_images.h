/* SPDX-License-Identifier: MIT. Runtime composition only; no Nikon image bytes. */
#ifndef Z72_NATIVE_CODE_IMAGES_H
#define Z72_NATIVE_CODE_IMAGES_H
#include "features.h"
#define Z72_CODE_IMAGES 60u
int z72_code_images_prepare(void);
void z72_code_images_install(struct z72_icon_resource *atlas);
z72_u32 z72_code_image(z72_u32 host,z72_u32 number,z72_u32 changed);
/* Bounded 36x36 grayscale PNG codec, also exercised with synthetic fixtures. */
int z72_code_decode(const unsigned char *png,z72_u32 bytes,unsigned char out[1296]);
void z72_code_encode(const unsigned char pixels[1296],unsigned char png[1400]);
#endif
