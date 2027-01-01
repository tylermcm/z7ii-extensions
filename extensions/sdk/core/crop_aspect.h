/* SPDX-License-Identifier: MIT */
#ifndef Z72_XPAN_ASPECT_H
#define Z72_XPAN_ASPECT_H
#include <stdint.h>

enum z72_viewfinder_area {
    Z72_VIEW_ORIGINAL=0, Z72_VIEW_XPAN=1, /* Existing XPANVIEW.CFG values. */
    Z72_VIEW_SQUARE, Z72_VIEW_5_4, Z72_VIEW_4_3, Z72_VIEW_16_9,
    Z72_VIEW_2_1, Z72_VIEW_239_100, Z72_VIEW_COUNT,
    /* Crops selected by the digital teleconverter, outside the saved list. */
    Z72_VIEW_TELE_1_4=Z72_VIEW_COUNT, Z72_VIEW_TELE_2_0, Z72_CROP_COUNT
};

/* Large JPEG sizes, with the C 1.70 image area property for each. */
struct z72_crop_source { uint16_t width,height; uint32_t image_area; };
enum { Z72_SOURCE_FX, Z72_SOURCE_WIDE, Z72_SOURCE_DX, Z72_SOURCE_COUNT };
static const struct z72_crop_source z72_crop_sources[Z72_SOURCE_COUNT]={
    [Z72_SOURCE_FX]={8256,5504,0}, [Z72_SOURCE_WIDE]={8256,4640,4}, [Z72_SOURCE_DX]={5408,3600,1}
};

struct z72_aspect_crop { uint16_t width,height,left,top; };

static inline int z72_crop_is_teleconverter(uint32_t area)
{
    return area>=Z72_VIEW_COUNT && area<Z72_CROP_COUNT;
}

static inline const struct z72_crop_source *z72_crop_image_area(uint32_t image_area)
{
    for (uint32_t i=0;i<Z72_SOURCE_COUNT;++i)
        if (z72_crop_sources[i].image_area==image_area) return &z72_crop_sources[i];
    return 0;
}

/* NV16 starts remain aligned to 64 bytes in both planes. Heights are
 * MCU-aligned and all four crop edges are shared with the mask and XMP.
 * The teleconverter keeps the shape of the source. Its factor multiplies the
 * selected image area, so DX offers a longer reach than FX at both settings. */
static inline int z72_aspect_crop(uint32_t area,uint32_t width,uint32_t height,struct z72_aspect_crop *crop)
{
    static const uint16_t sizes[Z72_SOURCE_COUNT][Z72_CROP_COUNT][2]={
        [Z72_SOURCE_FX]={
            [Z72_VIEW_XPAN]={8256,3048}, [Z72_VIEW_SQUARE]={5440,5440},
            [Z72_VIEW_5_4]={6848,5480}, [Z72_VIEW_4_3]={7232,5424},
            [Z72_VIEW_16_9]={8256,4640}, [Z72_VIEW_2_1]={8256,4128},
            [Z72_VIEW_239_100]={8256,3456},
            [Z72_VIEW_TELE_1_4]={5952,3968}, [Z72_VIEW_TELE_2_0]={4032,2688}
        },
        [Z72_SOURCE_WIDE]={
            [Z72_VIEW_XPAN]={8256,3048}, [Z72_VIEW_SQUARE]={4544,4544},
            [Z72_VIEW_5_4]={5696,4560}, [Z72_VIEW_4_3]={6080,4560},
            [Z72_VIEW_16_9]={8256,4640}, [Z72_VIEW_2_1]={8256,4128},
            [Z72_VIEW_239_100]={8256,3456},
            [Z72_VIEW_TELE_1_4]={5952,3344}, [Z72_VIEW_TELE_2_0]={4032,2264}
        },
        [Z72_SOURCE_DX]={
            [Z72_VIEW_TELE_1_4]={3872,2576}, [Z72_VIEW_TELE_2_0]={2720,1808}
        }
    };
    uint32_t source=0;
    while (source<Z72_SOURCE_COUNT && (width!=z72_crop_sources[source].width ||
                                       height!=z72_crop_sources[source].height)) ++source;
    if (!area || area>=Z72_CROP_COUNT || source==Z72_SOURCE_COUNT) return 0;
    const uint16_t *out=sizes[source][area];
    if (!out[0]) return 0;
    *crop=(struct z72_aspect_crop){out[0],out[1],(width-out[0])/2u,(height-out[1])/2u};
    return 1;
}

#endif
