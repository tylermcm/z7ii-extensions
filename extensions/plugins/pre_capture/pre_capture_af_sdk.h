/* SPDX-License-Identifier: MIT */
#include "inline_call.h"

#define AF_SDK_START 0x103ba6eau
#define AF_SDK_BYTES 0x556u

/* Only the worker publishes the address of its current stack request, from
 * the synchronous SDK entry until it returns. Native calls use other requests. */
static const z72_u32 *af_sdk_request;
static z72_u32 af_sdk_restore_mask;
static int af_sdk_hook_failed;

static z72_u32 local_af_active(void)
{
    /* Only the locally held AF source and a module-owned shutter/destination.
     * Other active AF masks, foreign capture, menus/playback/movie remain native.
     * Do not write the AF mask, AF activation setting or provider state. */
    if (!(LOAD(control)&~7u) || (!LOAD(half_latch) && !LOAD(in_flight) &&
        !destination_phase && !LOAD(release_pending)) || (view_blockers()&0x1fu)) return 0;
    if (CALL(0x1022bbd5u,z72_u32,void)()!=1) return 0;
    if (CALL(0x1022cfa7u,z72_u32,z72_u32)(0x5a)!=1 &&
        (!LOAD(sw1_af_held) || CALL(0x1022cfa7u,z72_u32,z72_u32)(0x58)!=1)) return 0;
    return CALL(0x1022bbd5u,z72_u32,void)()==1;
}

static z72_u32 local_control_busy(void)
{
    z72_u32 busy=WORD(0xb18693a8u) || WORD(0xb18693acu);
    if (busy && local_af_active()) return 0;
    return busy;
}

__attribute__((used,noinline))
static z72_u32 af_sdk_input_mask(const z72_u32 *request)
{
    z72_u32 mask=CALL(0x1022bbd5u,z72_u32,void)();
    if (request && request==LOAD(af_sdk_request) && mask==1 && local_af_active()) return 0;
    return mask;
}

__attribute__((used,noinline))
static z72_u32 af_sdk_capture_format(z72_u32 property,const z72_u32 *request)
{
    if (property==0x161au && request && request==LOAD(af_sdk_request)) return quality_setting;
    return CALL(0x1034ffbfu,z72_u32,z72_u32)(property);
}

/* C 1.70 keeps the request in r5 from entry through both BLs.
 * Tail branches preserve the original BL's return address. */
__attribute__((naked)) static void af_sdk_input_call(void)
{
    __asm__ volatile("mov r0,r5\n b.w af_sdk_input_mask");
}

__attribute__((naked)) static void af_sdk_format_call(void)
{
    __asm__ volatile("mov r1,r5\n b.w af_sdk_capture_format");
}

static const struct {
    struct z72_inline_site site;
    void (*target)(void);
} af_sdk_hooks[]={
    {{.site=0x103ba7c0u,.original=0xfa08f671u,.continuation=0xf672b910u,.island=0x100fffd0u},
     af_sdk_input_call},
    {{.site=0x103ba930u,.original=0xfb45f795u,.continuation=0xb2c67869u,.island=0x100fffd8u},
     af_sdk_format_call},
};

static int af_sdk_ready(void)
{
    /* The signature also covers the native request register and its lifetime. */
    z72_u32 hash=2166136261u;
    for (z72_u32 i=0;i<AF_SDK_BYTES;++i) hash=(hash^BYTE(AF_SDK_START+i))*16777619u;
    return hash==0x084406f6u;
}

static enum z72_inline_result af_sdk_install(void)
{
    if (af_sdk_hook_failed) return Z72_INLINE_MISMATCH;
    for (z72_u32 i=0;i<sizeof(af_sdk_hooks)/sizeof(af_sdk_hooks[0]);++i) {
        z72_u32 bit=1u<<i;
        if (af_sdk_restore_mask&bit) continue;
        enum z72_inline_result result=z72_inline_call_install(&af_sdk_hooks[i].site,(z72_u32)af_sdk_hooks[i].target);
        if (result==Z72_INLINE_MISMATCH) af_sdk_hook_failed=1;
        if (result!=Z72_INLINE_READY) return result;
        af_sdk_restore_mask|=bit;
    }
    return Z72_INLINE_READY;
}

static void af_sdk_restore(void)
{
    for (z72_u32 i=sizeof(af_sdk_hooks)/sizeof(af_sdk_hooks[0]);i--;) {
        z72_u32 bit=1u<<i;
        if (!(af_sdk_restore_mask&bit)) continue;
        enum z72_inline_result result=z72_inline_call_restore(&af_sdk_hooks[i].site,(z72_u32)af_sdk_hooks[i].target);
        if (result==Z72_INLINE_BUSY) return;
        /* Stop future enable attempts if either site can no longer be verified.
         * Any callback still reachable has no owned request and forwards. */
        if (result==Z72_INLINE_MISMATCH) af_sdk_hook_failed=1;
        af_sdk_restore_mask&=~bit;
    }
}

__attribute__((noinline)) static z72_u32 af_capture(const z72_u32 *request,void *callback)
{
    STORE(af_sdk_request,request);
    z72_u32 result=CALL(AF_SDK_START+1u,z72_u32,const z72_u32 *,void *)(request,callback);
    STORE(af_sdk_request,0);
    return result;
}
