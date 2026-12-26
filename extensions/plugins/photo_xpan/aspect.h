/* SPDX-License-Identifier: MIT */
#ifndef Z72_XPAN_ASPECT_H
#define Z72_XPAN_ASPECT_H
#include <stdint.h>

enum z72_viewfinder_area {
    Z72_VIEW_ORIGINAL=0, Z72_VIEW_XPAN=1, /* Existing XPANVIEW.CFG values. */
    Z72_VIEW_SQUARE, Z72_VIEW_5_4, Z72_VIEW_4_3, Z72_VIEW_16_9,
    Z72_VIEW_2_1, Z72_VIEW_239_100, Z72_VIEW_COUNT
};

enum { Z72_XPAN_SOURCE_WIDTH=8256, Z72_XPAN_FX_HEIGHT=5504, Z72_XPAN_WIDE_HEIGHT=4640 };

struct z72_aspect_crop { uint16_t width,height,left,top; };

/* NV16 starts remain aligned to 64 bytes in both planes. Heights are
 * MCU-aligned and all four crop edges are shared with the mask and XMP. */
static inline int z72_aspect_crop(uint32_t area,uint32_t width,uint32_t height,struct z72_aspect_crop *crop)
{
    static const uint16_t sizes[2][Z72_VIEW_COUNT][2]={
        {
            [Z72_VIEW_XPAN]={8256,3048}, [Z72_VIEW_SQUARE]={5440,5440},
            [Z72_VIEW_5_4]={6848,5480}, [Z72_VIEW_4_3]={7232,5424},
            [Z72_VIEW_16_9]={8256,4640}, [Z72_VIEW_2_1]={8256,4128},
            [Z72_VIEW_239_100]={8256,3456}
        },{
            [Z72_VIEW_XPAN]={8256,3048}, [Z72_VIEW_SQUARE]={4544,4544},
            [Z72_VIEW_5_4]={5696,4560}, [Z72_VIEW_4_3]={6080,4560},
            [Z72_VIEW_16_9]={8256,4640}, [Z72_VIEW_2_1]={8256,4128},
            [Z72_VIEW_239_100]={8256,3456}
        }
    };
    if (!area || area>=Z72_VIEW_COUNT || width!=Z72_XPAN_SOURCE_WIDTH ||
        (height!=Z72_XPAN_FX_HEIGHT && height!=Z72_XPAN_WIDE_HEIGHT)) return 0;
    const uint16_t *out=sizes[height==Z72_XPAN_WIDE_HEIGHT][area];
    *crop=(struct z72_aspect_crop){out[0],out[1],(width-out[0])/2u,(height-out[1])/2u};
    return 1;
}

#endif
