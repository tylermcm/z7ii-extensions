/* SPDX-License-Identifier: MIT */
#define Z72_VALUE_PICTURE_DATA
#include "feature_labels.h"
#include "features.h"
#include "value_pictures.h"

typedef z72_u32 u32;
enum { MASK_FLAGS=0x100u,
       SOURCE_COUNT=sizeof(z72_picture_sources)/sizeof(*z72_picture_sources) };

static unsigned char png[Z72_PICTURE_COUNT][Z72_PICTURE_PNG_BYTES] __attribute__((aligned(4)));
static unsigned char shown[Z72_PICTURE_COUNT][Z72_PICTURE_PNG_BYTES] __attribute__((aligned(4)));
static unsigned char canvas[Z72_PICTURE_PIXELS],pixels[Z72_PICTURE_PIXELS],scratch[Z72_PICTURE_RAW];
static struct z72_icon_resource images[Z72_PICTURE_COUNT];
static unsigned char ready[Z72_PICTURE_COUNT];
static u32 ids[Z72_PICTURE_COUNT],first,places,used;
struct z72_menu_resources z72_value_picture_resources={.images=images};

/* Nikon's stock image descriptor (C 1.70 firmware, read-only). */
static const struct z72_icon_resource *nikon(u32 image)
{
    return (const struct z72_icon_resource *)Z72_FACTORY_ICON_TABLE+image;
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

void z72_value_pictures_bind(u32 first_icon,u32 limit)
{
    u32 count=0;
    first=first_icon;
    places=used=0;
    for (u32 p=0;p<Z72_PICTURE_COUNT;++p) {
        ids[p]=0;
        ready[p]=compose(p)!=0;
        count+=ready[p];
    }
    u32 capacity=limit>first_icon ? limit-first_icon : 0;
    if (count>capacity) count=capacity;
    for (u32 i=0;i<count;++i)
        images[i]=(struct z72_icon_resource){MASK_FLAGS,Z72_PICTURE_PNG_BYTES,{0,0},shown[i]};
    z72_value_picture_resources.icons=places=count;
}

z72_u32 z72_value_picture_id(enum z72_value_picture picture)
{
    if ((u32)picture>=Z72_PICTURE_COUNT || !ready[picture]) return 0;
    u32 id=__atomic_load_n(&ids[picture],__ATOMIC_ACQUIRE);
    if (id || __atomic_load_n(&used,__ATOMIC_RELAXED)>=places) return id;
    u32 place=__atomic_fetch_add(&used,1u,__ATOMIC_RELAXED);
    if (place>=places) return 0;
    for (u32 i=0;i<Z72_PICTURE_PNG_BYTES;++i) shown[place][i]=png[picture][i];
    id=first+place;
    __atomic_store_n(&ids[picture],id,__ATOMIC_RELEASE);
    return id;
}
