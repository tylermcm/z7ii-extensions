/* SPDX-License-Identifier: MIT */
#define Z72_VALUE_PICTURE_DATA
#include "features.h"
#include "value_pictures.h"

typedef z72_u32 u32;
enum { NIKON_TABLE=0x110595dcu, NIKON_NONE=0xd7u, MASK_FLAGS=0x100u,
       SOURCE_COUNT=sizeof(z72_picture_sources)/sizeof(*z72_picture_sources) };

static unsigned char png[Z72_PICTURE_COUNT][Z72_PICTURE_PNG_BYTES] __attribute__((aligned(4)));
static unsigned char canvas[Z72_PICTURE_PIXELS],pixels[Z72_PICTURE_PIXELS],scratch[Z72_PICTURE_RAW];
static struct z72_icon_resource images[Z72_PICTURE_COUNT];
static u32 ids[Z72_PICTURE_COUNT];

/* Nikon's stock image descriptor (C 1.70 firmware, read-only). */
static const struct z72_icon_resource *nikon(u32 image)
{
    return (const struct z72_icon_resource *)NIKON_TABLE+image;
}

/* Decode one checked source picture into pixels; remembers the last one. */
static int load(u32 source)
{
    static u32 loaded=~0u;
    if (loaded==source) return 1;
    loaded=~0u;
    const struct z72_picture_source *want=&z72_picture_sources[source];
    const struct z72_icon_resource *have=nikon(want->image);
    if (have->flags!=MASK_FLAGS || have->bytes!=want->bytes ||
        !z72_picture_decode(have->data,have->bytes,pixels,scratch) || z72_picture_hash(pixels)!=want->hash) return 0;
    loaded=source;
    return 1;
}

static int compose(u32 picture)
{
    for (u32 i=0;i<Z72_PICTURE_PIXELS;++i) canvas[i]=0;
    for (u32 i=z72_picture_first[picture];i<z72_picture_first[picture+1];++i) {
        const struct z72_picture_piece *piece=&z72_picture_pieces[i];
        if (piece->source>=SOURCE_COUNT || !load(piece->source) || !z72_picture_place(canvas,pixels,piece)) return 0;
    }
    z72_picture_encode(canvas,png[picture]);
    return 1;
}

void z72_value_pictures_bind(u32 first_icon)
{
    for (u32 p=0;p<Z72_PICTURE_COUNT;++p) {
        if (compose(p)) {
            images[p]=(struct z72_icon_resource){MASK_FLAGS,Z72_PICTURE_PNG_BYTES,{0,0},png[p]};
            ids[p]=first_icon+p;
        } else {
            images[p]=*nikon(NIKON_NONE); /* Never shown: the caller keeps its text value. */
            ids[p]=0;
        }
    }
}

z72_u32 z72_value_picture_id(enum z72_value_picture picture)
{
    return (u32)picture<Z72_PICTURE_COUNT ? ids[picture] : 0;
}

const struct z72_menu_resources z72_value_picture_resources={.icons=Z72_PICTURE_COUNT,.images=images};
