/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXCEPTION_H
#define Z72_EXCEPTION_H

#include <stdint.h>

enum { EXCEPTION_MAGIC=0x45584331u, EXCEPTION_BYTES=0x60000u };

/* An erased byte can follow a usable prefix when writing was interrupted. */
static inline uint32_t exception_length(const volatile unsigned char *data,int *complete)
{
    *complete=0;
    if (!data || data[0]!=0x1b) return 0;
    for (uint32_t i=1;i<EXCEPTION_BYTES;++i) {
        unsigned char byte=data[i];
        if (!byte || byte==0xff) {
            *complete=!byte;
            return i;
        }
    }
    return EXCEPTION_BYTES;
}

#ifdef Z72_SUBJECT_AF_SLAVE
/* Immutable after publication. Never borrow the firmware's live print buffer. */
static _Alignas(64) unsigned char exception_snapshot[EXCEPTION_BYTES];

static void publish_exception(void)
{
    const volatile unsigned char *source=(const volatile unsigned char *)0x11fa0000u;
    uint32_t i=0;
    do {
        unsigned char byte=source[i];
        exception_snapshot[i++]=byte;
        if ((i==1 && byte!=0x1b) || !byte || byte==0xff) break;
    } while (i<EXCEPTION_BYTES);
    z72_slave_peer_clean(exception_snapshot,i);
}
#endif
#endif
