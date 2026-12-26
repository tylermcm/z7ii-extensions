/* SPDX-License-Identifier: MIT */
#ifndef Z72_XPAN_PREVIEW_CROP_H
#define Z72_XPAN_PREVIEW_CROP_H

#include "jpeg_crop.h"

uint32_t z72_xpan_encode_preview(uint32_t request,uint32_t owner,z72_jpeg_encoder encode,void *context);
int z72_xpan_rgb_preview_install(void);
int z72_xpan_nef_preview_install(void);

#endif
