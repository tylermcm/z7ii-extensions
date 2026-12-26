/* SPDX-License-Identifier: MIT */
#include "stamp.h"
#include "../../sdk/abi/slave_peer.h"
#include "../photo_xpan/preview_crop.h"

typedef uint32_t u32;

#ifdef Z72_STAMP_SLAVE
static u32 encode(u32 request)
{
    u32 (*native)(u32)=(void *)0x1012e28fu;
    struct stamp_style style;
    if (!z72_stamp_slave_snapshot(&style)) return native(request);
    return z72_stamp_encode_previews(request,native,&style);
}

/* Crop first: the date belongs on the picture that is kept. */
static u32 preview(u32 request) { return z72_xpan_encode_previews(request,encode); }

void z72_stamp_slave_preview_install(void)
{
    static const struct { u32 slot,next; } routes[]={
        {0xc1931dc4u,0x1012ec85u},{0xc1933fc0u,0x1012e2c9u}
    };
    for (unsigned i=0;i<2;++i) {
        const volatile u32 *slots=(const void *)routes[i].slot;
        if (slots[-3]!=0x1012dd71u || slots[-2] || slots[-1] ||
            slots[0]!=0x1012e28fu || slots[3]!=routes[i].next) return;
    }
    for (unsigned i=0;i<2;++i) {
        u32 *slot=(void *)routes[i].slot;
        __atomic_store_n(slot,(u32)preview,__ATOMIC_RELEASE);
        z72_slave_peer_clean(slot,sizeof(*slot));
    }
}
#else
#include "../../sdk/core/inline_call.h"

static __attribute__((naked)) u32 native_preview(u32 request)
{
    __asm__ volatile("push {r4,lr}\n mov r4,r0\n ldr.w pc, 1f\n .p2align 2\n1: .word 0x102c807b");
}

static u32 encode(u32 request)
{
    struct stamp_style style;
    if (!z72_stamp_master_snapshot(&style)) return native_preview(request);
    return z72_stamp_encode_previews(request,native_preview,&style);
}

static u32 preview(u32 request) { return z72_xpan_encode_previews(request,encode); }

int z72_stamp_master_preview_install(void)
{
    static const struct z72_inline_site site={0x102c8076u,0x4604b510u,0xf8d068c0u,0x100ffc10u};
    static enum z72_inline_result hook=Z72_INLINE_BUSY;
    if (hook==Z72_INLINE_BUSY) hook=z72_inline_entry_install(&site,(u32)preview);
    return hook==Z72_INLINE_READY;
}
#endif
