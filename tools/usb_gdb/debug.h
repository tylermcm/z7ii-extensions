/* SPDX-License-Identifier: MIT */
#ifndef Z72_USB_GDB_DEBUG_H
#define Z72_USB_GDB_DEBUG_H

#include <stdint.h>

enum { DEBUG_MAIN, DEBUG_SLAVE, DEBUG_ENGINE_COUNT };
enum { DEBUG_LEASE_MS=8000, DEBUG_STACK_BYTES=512, DEBUG_REGISTER_COUNT=17, DEBUG_IMAGE_READ_BYTES=256 };
enum { DEBUG_MAGIC=0x4742325au, DEBUG_VERSION=2 };

struct debug_sample {
    uint32_t stack_bytes,counter_value;
    uint32_t regs[DEBUG_REGISTER_COUNT];
    unsigned char stack[DEBUG_STACK_BYTES];
};

struct debug_mailbox {
    /* Main writes requests. The other lines are written only by the slave. */
    _Alignas(64) volatile struct { uint32_t ticket,heartbeat; } request;
    _Alignas(64) struct { uint32_t image_end,counter_address; } info;
    _Alignas(64) volatile uint32_t reply_ticket;
    _Alignas(64) struct debug_sample sample;
};

extern __attribute__((visibility("hidden"))) const unsigned char __module_base[],__image_end[];
extern __attribute__((visibility("hidden"))) volatile uint32_t debug_counter;

static inline void debug_copy(void *to,const volatile void *from,uint32_t bytes)
{
    unsigned char *dest=to;
    const volatile unsigned char *source=from;
    for (uint32_t i=0;i<bytes;++i) dest[i]=source[i];
}

static inline uint32_t debug_sample_bytes(uint32_t stack_bytes)
{
    return __builtin_offsetof(struct debug_sample,stack)+stack_bytes;
}

void z72_debug_worker(void);
uint32_t z72_debug_request(void);
void z72_debug_publish(uint32_t ticket,const struct debug_sample *sample);
void z72_debug_sleep(uint32_t ms);

#endif
