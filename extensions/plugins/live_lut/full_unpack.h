/* SPDX-License-Identifier: MIT */
#ifndef Z72_FULL_UNPACK_H
#define Z72_FULL_UNPACK_H

/* Four packed YUV triples occupy three aligned words. The expanded words
 * still contain Y in bits 7:0, U in bits 15:8, V in bits 23:16. */
#define RAW_HASH_PIXEL(pixel) \
    "uxtb r3, " pixel "\n" \
    "ubfx r4, " pixel ", #8, #8\n" \
    "eor %[hash], %[hash], r3\n" \
    "mul %[hash], %[hash], %[prime]\n" \
    "eor %[hash], %[hash], r4\n" \
    "mul %[hash], %[hash], %[prime]\n" \
    "eor %[hash], %[hash], " pixel ", lsr #16\n" \
    "mul %[hash], %[hash], %[prime]\n"

static inline uint32_t unpack_raw_main(uint32_t *out,const unsigned char *data,uint32_t hash)
{
    const unsigned char *end=data+RAW_CHUNK;
    __asm__ volatile(
        "1: ldmia %[src]!, {r3-r5}\n"
        "ubfx r6, r3, #0, #24\n"
        "lsr r8, r3, #24\n"
        "bfi r8, r4, #8, #16\n"
        "lsr r9, r4, #16\n"
        "bfi r9, r5, #16, #8\n"
        "lsr r10, r5, #8\n"
        "stmia %[dst]!, {r6,r8-r10}\n"
        RAW_HASH_PIXEL("r6")
        RAW_HASH_PIXEL("r8")
        RAW_HASH_PIXEL("r9")
        RAW_HASH_PIXEL("r10")
        "cmp %[src], %[end]\n"
        "bne 1b"
        : [dst] "+&r"(out), [src] "+&r"(data), [hash] "+&r"(hash)
        : [end] "r"(end), [prime] "r"(16777619u)
        : "r3","r4","r5","r6","r8","r9","r10","cc","memory");
    return hash;
}

#undef RAW_HASH_PIXEL
#endif
