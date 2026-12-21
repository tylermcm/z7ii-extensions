/* SPDX-License-Identifier: MIT */
/* Burst period test: an experiment, not a camera feature.
 *
 * Nikon's interval function (C 1.70 0x1035A7D2) maps a rate index from the
 * rate selector (0x1035A712) to the burst period in milliseconds. In C H
 * extended, 12-bit, Single-point AF, the selector asks for index 9, which the
 * interval function maps to 100 ms (10 fps). The selector reads no argument
 * identified as the shutter type, so whether mechanical and EFC shutter both
 * land here is not decoded; the period records in the log show it per burst.
 * This build returns Z72_BURST_PERIOD_MS instead, in that one case only.
 * Every other call returns Nikon's own value unchanged.
 *
 * Index 9 has no other source: the selector returns it only in its C H
 * extended branch (release mode 1, continuous mode 2) with the 14-bit and
 * silent flags clear and the Single-point condition set; the C L clamp
 * (0x1035A7AE) only lowers C L results (at most index 4); property 0x200
 * forces index 2. Every caller of the interval function in the master
 * (0x1022B598, 0x1022CD84 and the tail branches at 0x1035A866 and
 * 0x1035A894) passes the selector's or the clamp's result. The flags the
 * interval function receives (r1 = 14-bit, r2 = silent) are checked again
 * here, so a 14-bit or silent call is never changed even if it carried 9.
 *
 * Built only into the frame timing logger (build_modules.py --frame-timing
 * --burst-period MS), which records every call. See docs/burst-period-test.md. */
#include "burst_period.h"
#include "inline_call.h"

typedef z72_u32 u32;

#ifndef Z72_BURST_PERIOD_MS
#error "build with --burst-period MS"
#endif
#if Z72_BURST_PERIOD_MS!=90 && Z72_BURST_PERIOD_MS!=83 && Z72_BURST_PERIOD_MS!=76 && Z72_BURST_PERIOD_MS!=71
#error "Z72_BURST_PERIOD_MS must be 90, 83, 76 or 71"
#endif

enum {
    /* Selector, C L clamp, interval function and both tail wrappers, contiguous. */
    CHAIN=0x1035a712u, CHAIN_BYTES=0x184u, CHAIN_HASH=0xf138e607u,
    /* Shared epilogue 'pop.w {r4-r8,pc}' the interval function branches to. */
    EPILOGUE=0x1035a14au, EPILOGUE_BYTES=4u, EPILOGUE_HASH=0x50867b83u,
    TARGET_INDEX=9u, STOCK_MS=100u, ATTEMPTS=40u
};

/* Island 0x100FFF30 is zero in the stock master and used by no other hook. */
static const struct z72_inline_site interval_site={
    .site=0x1035a7d2u,.original=0x41f0e92du,.continuation=0x46162400u,.island=0x100fff30u
};
static u32 hook_state,attempts;

static u32 hash(u32 address,u32 bytes)
{
    const volatile unsigned char *p=(const void *)address;
    u32 value=2166136261u;
    for (u32 i=0;i<bytes;++i) value=(value^p[i])*16777619u;
    return value;
}

__attribute__((noinline)) static int stock(void) /* also called by the emulator test */
{
    return hash(CHAIN,CHAIN_BYTES)==CHAIN_HASH && hash(EPILOGUE,EPILOGUE_BYTES)==EPILOGUE_HASH;
}

/* Replays the overwritten 'push.w {r4-r8,lr}' and continues in Nikon's code. */
__attribute__((naked,noinline,aligned(4)))
static u32 nikon_interval(u32 index __attribute__((unused)),u32 bit14 __attribute__((unused)),
                          u32 silent __attribute__((unused)))
{
    __asm__ volatile("push.w {r4-r8,lr}\n ldr.w pc,[pc,#0]\n .word 0x1035a7d7");
}

static u32 interval(u32 index,u32 bit14,u32 silent)
{
    u32 nikon=nikon_interval(index,bit14,silent),result=nikon;
    if (index==TARGET_INDEX && nikon==STOCK_MS && bit14!=1u && silent!=1u) result=Z72_BURST_PERIOD_MS;
    z72_frame_timing_period((u32)__builtin_return_address(0),index,nikon,result);
    return result;
}

void z72_burst_period_install(void)
{
    if (__atomic_load_n(&hook_state,__ATOMIC_ACQUIRE)!=Z72_BURST_PERIOD_MISSING || attempts>=ATTEMPTS) return;
    ++attempts;
    enum z72_inline_result result=stock() ? z72_inline_entry_install(&interval_site,(u32)interval) :
                                            Z72_INLINE_MISMATCH;
    /* Busy leaves the status missing; the logger tries again outside a burst,
     * a bounded number of times. */
    if (result==Z72_INLINE_READY) __atomic_store_n(&hook_state,Z72_BURST_PERIOD_ON,__ATOMIC_RELEASE);
    else if (result==Z72_INLINE_MISMATCH) __atomic_store_n(&hook_state,Z72_BURST_PERIOD_MISMATCH,__ATOMIC_RELEASE);
}

enum z72_burst_period_status z72_burst_period_status(void)
{
    return (enum z72_burst_period_status)__atomic_load_n(&hook_state,__ATOMIC_ACQUIRE);
}
