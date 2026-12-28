/* SPDX-License-Identifier: MIT */
#ifndef Z72_JPEG_BACKUP_H
#define Z72_JPEG_BACKUP_H

/* Each synchronous encoder layer owns a separate CPU-only pixel backup.
 * Only the original image planes are passed to the hardware. */
#if defined(Z72_ISP_SLAVE_SERVICE) || defined(Z72_STAMP_SLAVE)
/* The slave runs its own encoder and cannot address main private RAM. */
typedef unsigned char *z72_jpeg_backup;

static inline unsigned char *z72_jpeg_backup_acquire(z72_jpeg_backup *backup,unsigned bytes)
{
    unsigned char *(*alloc)(unsigned,unsigned)=(void *)0x10069db9u;
    *backup=alloc(bytes,0);
    if (!*backup) *backup=alloc(bytes,1);
    return *backup;
}

static inline void z72_jpeg_backup_release(z72_jpeg_backup *backup)
{
    ((void (*)(void *))0x10069e07u)(*backup);
    *backup=0;
}
#else
#include "work_buffer.h"
typedef struct z72_buffer z72_jpeg_backup;

static inline unsigned char *z72_jpeg_backup_acquire(z72_jpeg_backup *backup,unsigned bytes)
{
    return z72_buffer_acquire(backup,bytes,Z72_LOCAL_ONLY) ? backup->data : 0;
}

static inline void z72_jpeg_backup_release(z72_jpeg_backup *backup)
{
    z72_buffer_release(backup);
}
#endif
#endif
