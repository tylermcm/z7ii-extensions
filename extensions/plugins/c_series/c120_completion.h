/* SPDX-License-Identifier: MIT */
/* C 1.70 VrMx output lane 2. The native asynchronous cache operation
 * looks up lane 1's work after that work may already have been freed.
 * 0x1024174C and 0x1024193A save lane 2's actual DMA destination in
 * [r11+8], also passed to its completion callback at 0x10241570. */
static u32 c120_completion_installed;
static const struct z72_inline_site c120_completion_site={
    .site=0x1024154au,.original=0x0004f8d9u,.continuation=0x10d0f8d0u,.island=0x100ffa88u
};

__attribute__((used,noinline)) static int c120_lane_two(void)
{
    if (LOAD(state)!=SAVE) return 0;
    return 1;
}

__attribute__((naked)) static void c120_complete(void)
{
    __asm volatile(
        "push.w {r0-r3,r12,lr}\n"
        "bl c120_lane_two\n"
        "cmp r0,#0\n"
        "pop.w {r0-r3,r12,lr}\n"
        "beq 1f\n"
        "ldr.w r1,[r11,#8]\n"
        "cmp.w r1,#0x100000\n"
        "blo 2f\n"
        "ldr.w pc,4f\n"
        "1: ldr.w r0,[r9,#4]\n"
        "ldr.w pc,5f\n"
        /* Even with no cache span, let VrMx deliver 0x0422000C. */
        "2: ldr.w pc,6f\n"
        ".p2align 2\n"
        "4: .word 0x10241553\n"
        "5: .word 0x1024154f\n"
        "6: .word 0x1024155d\n");
}

static int install_c120_completion(void)
{
    if (LOAD(c120_completion_installed)) return 1;
    if (z72_inline_replace_install(&c120_completion_site,(u32)c120_complete)!=Z72_INLINE_READY)
        return 0;
    STORE(c120_completion_installed,1);
    return 1;
}
