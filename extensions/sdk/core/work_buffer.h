/* SPDX-License-Identifier: MIT */
#ifndef Z72_WORK_BUFFER_H
#define Z72_WORK_BUFFER_H
#include "z72.h"

/* Main CPU task context. Zero-initialize, keep the handle at a stable
 * address, and release after the last consumer. Contents are unspecified. */
enum z72_buffer_source {
    Z72_BUFFER_NONE, Z72_BUFFER_LOCAL, Z72_BUFFER_HEAP=3, Z72_BUFFER_GENERAL
};
struct z72_buffer {
    unsigned char *data;
    void *owner;
    enum z72_buffer_source source;
};

/* Prefer main private RAM. Native pools require explicit opt-in, for
 * example when a peripheral can only address shared RAM. */
enum {
    Z72_LOCAL_ONLY=0, Z72_ALLOW_NATIVE=2, Z72_NATIVE_ONLY=4
};
int z72_buffer_acquire(struct z72_buffer *buffer,z72_u32 bytes,z72_u32 flags);
/* For hardware buffers, alignment must be a power of two from 64 B to 1 MiB.
 * Local keep excludes the top of the workspace. Native keep is the minimum
 * free space after a request in General (0) or Heap (1). */
int z72_buffer_acquire_local(struct z72_buffer *buffer,z72_u32 bytes,z72_u32 alignment,z72_u32 keep);
int z72_buffer_acquire_native(struct z72_buffer *buffer,z72_u32 bytes,z72_u32 alignment,
                              z72_u32 pool,z72_u32 keep);
void z72_buffer_release(struct z72_buffer *buffer);
#endif
