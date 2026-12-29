/* SPDX-License-Identifier: MIT */
#include "debug.h"

static uint32_t stack_top;
volatile uint32_t debug_counter;

void z72_debug_checkpoint(void);

void z72_debug_capture(const uint32_t *regs)
{
    uint32_t ticket=z72_debug_request();
    if (!ticket) return;

    struct debug_sample sample;
    uint32_t sp=regs[13];
    uint32_t bytes=stack_top>=sp ? stack_top-sp : 0;
    if (bytes>DEBUG_STACK_BYTES) bytes=DEBUG_STACK_BYTES;
    sample.stack_bytes=bytes;
    sample.counter_value=debug_counter;
    debug_copy(sample.regs,regs,sizeof(sample.regs));
    debug_copy(sample.stack,(const void *)sp,bytes);
    z72_debug_publish(ticket,&sample);
    while (z72_debug_request()==ticket) z72_debug_sleep(10);
}

static __attribute__((noinline)) void debug_iteration(void)
{
    ++debug_counter;
    z72_debug_checkpoint();
    /* Keep a normal call frame for looking at the checkpoint's caller. */
    __asm__ volatile("" ::: "memory");
}

void z72_debug_worker(void)
{
    __asm__ volatile("mov %0,sp" : "=r"(stack_top));
    for (;;) {
        if (z72_debug_request()) debug_iteration();
        z72_debug_sleep(50);
    }
}
