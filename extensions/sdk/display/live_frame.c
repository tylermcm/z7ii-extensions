/* SPDX-License-Identifier: MIT */
#include "live_frame.h"
#include "features.h"

typedef z72_u32 u32;

/* The native consumer has popped the source and still owns its descriptor
 * and planes at this call. Both display routes pass the descriptor in r5. */
static const struct z72_inline_site frame_site={
    .site=0x103e1deau,.original=0xfbc0f0f5u,.continuation=0xf20d983du,.island=0x100fff40u
};
static u32 installed;
static const void *current_packet;
const void *z72_live_frame_packet(void) { return current_packet; }

__attribute__((used,noinline))
static u32 frame_ready(u32 route,const void *packet,u32 frame)
{
    if (route==0 || route==2) {
        current_packet=packet;
        for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
            const struct z72_feature *feature=z72_feature_registry[i];
            if (feature->observe_display_frame) feature->observe_display_frame(route,frame);
        }
    }
    return ((u32 (*)(u32,const void *))0x104d756fu)(route,packet);
}

__attribute__((naked)) static u32 capture(u32 route,const void *packet)
{
    __asm__ volatile("mov r2,r5\n b frame_ready");
}

enum z72_inline_result z72_live_frame_install(void)
{
    if (__atomic_load_n(&installed,__ATOMIC_ACQUIRE)) return Z72_INLINE_READY;
    enum z72_inline_result result=z72_inline_call_install(&frame_site,(u32)capture);
    if (result==Z72_INLINE_READY) __atomic_store_n(&installed,1,__ATOMIC_RELEASE);
    return result;
}
