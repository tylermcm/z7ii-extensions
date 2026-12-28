/* Host harness: firmware calls are routed to host stubs. */
#pragma once
#include <stdint.h>
void *harness_call(unsigned long address);
unsigned harness_word(unsigned long address);

/* Model the camera's single merge worker. Its private allocations are
 * 64-byte aligned and share a byte budget independent of the native pools. */
#include <stdlib.h>
#include "work_buffer.h"

static size_t harness_private_used;

static inline int harness_acquire(struct z72_buffer *b,unsigned bytes,unsigned policy)
{
    if (b->data || !bytes) return 0;
    if (policy==Z72_NATIVE_ONLY) {
        for (int pool=1;pool>=0;--pool) {
            unsigned id=harness_word(0xb1f7cbacu+20u*pool),info[4];
            int (*query)(unsigned,unsigned *)=harness_call(0x10104788u);
            void *(*alloc)(unsigned,unsigned)=harness_call(0x1034fe31u);
            if (!id || query(id,info) || info[1] || info[3]<bytes+63u ||
                info[2]<bytes+63u+(2u<<20)) continue;
            b->owner=alloc(bytes+63u,pool);
            if (!b->owner) continue;
            b->source=pool ? Z72_BUFFER_HEAP : Z72_BUFFER_GENERAL;
            b->data=(void *)(((uintptr_t)b->owner+63u)&~(uintptr_t)63u);
            return 1;
        }
        return 0;
    }
    const char *limit=getenv("HARNESS_PRIVATE_BYTES");
    size_t capacity=limit ? strtoul(limit,0,0) : (35u<<20);
    size_t size=((size_t)bytes+63u)&~(size_t)63u;
    if (harness_private_used+size>capacity) return 0;
    size_t *raw=malloc(sizeof(*raw)+63u+size);
    if (!raw) return 0;
    *raw=size;
    harness_private_used+=size;
    b->owner=raw;
    b->source=Z72_BUFFER_LOCAL;
    b->data=(void *)(((uintptr_t)(raw+1)+63u)&~(uintptr_t)63u);
    return 1;
}

static inline void harness_release(struct z72_buffer *b)
{
    if (!b->owner) return;
    if (b->source==Z72_BUFFER_LOCAL) {
        harness_private_used-=*(size_t *)b->owner;
        free(b->owner);
    } else {
        void (*release)(void *)=harness_call(0x1034fe7fu);
        release(b->owner);
    }
    *b=(struct z72_buffer){0};
}

#define z72_buffer_acquire harness_acquire
#define z72_buffer_release harness_release
