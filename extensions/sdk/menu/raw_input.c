/* SPDX-License-Identifier: MIT */
#include "raw_input.h"
#include "features.h"

typedef z72_u32 u32;
enum { INPUT_PACKET=0xb1f7a5acu };
static const struct z72_inline_site packet_site={
    .site=0x1038b698u,.original=0xfef1f7ffu,.continuation=0x07a84c52u,.island=0x100fff00u
};
static u32 installed;
static void (*remap)(u32),(*movie_remap)(u32);

static void input_stage(void)
{
    ((void (*)(void))0x1038b47fu)();
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->observe_raw_input) feature->observe_raw_input(INPUT_PACKET);
    }
    void (*map)(u32)=__atomic_load_n(&remap,__ATOMIC_ACQUIRE);
    if (map) map(INPUT_PACKET);
    map=__atomic_load_n(&movie_remap,__ATOMIC_ACQUIRE);
    if (map) map(INPUT_PACKET);
}

enum z72_inline_result z72_raw_input_install(void)
{
    if (__atomic_load_n(&installed,__ATOMIC_ACQUIRE)) return Z72_INLINE_READY;
    enum z72_inline_result result=z72_inline_call_install(&packet_site,(u32)input_stage);
    if (result==Z72_INLINE_READY) __atomic_store_n(&installed,1,__ATOMIC_RELEASE);
    return result;
}

void z72_raw_input_route(void (*map)(u32))
{
    __atomic_store_n(&remap,map,__ATOMIC_RELEASE);
}

void z72_raw_input_movie_route(void (*map)(u32))
{
    __atomic_store_n(&movie_remap,map,__ATOMIC_RELEASE);
}
