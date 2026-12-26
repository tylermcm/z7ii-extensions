/* SPDX-License-Identifier: MIT */
#ifndef Z72_FULL_COPY_H
#define Z72_FULL_COPY_H

/* CTR.DminLine counts words in powers of two. All tile buffers start
 * on 64-byte boundaries. Keep the conservative stride on other CPUs. */
static inline unsigned full_cache_stride(void)
{
    unsigned ctr;
    __asm__ volatile("mrc p15,0,%0,c0,c0,1" : "=r"(ctr));
    return ((ctr>>16)&15u)==4 ? 64u : 32u;
}

static inline void full_tile_sync(unsigned char *data,unsigned bytes,int clean)
{
    unsigned stride=full_cache_stride();
    __asm__ volatile("dsb sy" ::: "memory");
    for(unsigned i=0;i<bytes;i+=stride) {
        if(clean)
            __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(data+i) : "memory");
        else
            __asm__ volatile("mcr p15,0,%0,c7,c6,1" :: "r"(data+i) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/* Both native memcpy paths alternate 16-byte loads and stores. This path
 * requires aligned, nonempty spans with an exact multiple of 32 bytes. */
static inline void full_copy_aligned(unsigned char *dst,const unsigned char *src,unsigned bytes)
{
    __asm__ volatile(
        "1: ldmia %1!, {r3-r6,r8-r11}\n"
        "stmia %0!, {r3-r6,r8-r11}\n"
        "subs %2, %2, #32\n"
        "bne 1b"
        : "+&r"(dst),"+&r"(src),"+&r"(bytes)
        : : "r3","r4","r5","r6","r8","r9","r10","r11","cc","memory");
}
#endif
