/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_FRAME_BUFFER_H
#define Z72_MOVIE_FRAME_BUFFER_H

#include "movie_raw_source.h"
#include "work_buffer.h"

/* Raster and the encoder receive physical addresses. The SDK verifies the
 * private identity mapping. Check native allocations before publishing. */
static inline int z72_movie_frame_native(struct z72_buffer *buffer,z72_u32 bytes,
                                         z72_u32 alignment,z72_u32 pool,z72_u32 keep)
{
    if (!z72_buffer_acquire_native(buffer,bytes,alignment,pool,keep)) return 0;
    if (z72_raw_identity_span((z72_u32)buffer->data,bytes)) return 1;
    z72_buffer_release(buffer);
    return 0;
}

static inline int z72_movie_frame_acquire(struct z72_buffer *buffer,z72_u32 bytes,z72_u32 keep)
{
    return z72_buffer_acquire_local(buffer,bytes,512u,keep) ||
           z72_movie_frame_native(buffer,bytes,512u,0u,2u<<20) ||
           z72_movie_frame_native(buffer,bytes,512u,1u,2u<<20);
}

#endif
