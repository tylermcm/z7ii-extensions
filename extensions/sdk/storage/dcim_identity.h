/* SPDX-License-Identifier: MIT */
#ifndef Z72_DCIM_IDENTITY_H
#define Z72_DCIM_IDENTITY_H

#include "card_read.h"

/* Catalogue time, size and high size word of one physical DCF file. */
struct z72_file_identity { z72_u32 time,size,high; };

/* 1: the file is present, 0: it is absent, -1: the catalogue cannot tell.
 * No card access by the caller: this is a catalogue query only. */
static inline int z72_file_identity(z72_u32 id,struct z72_file_identity *identity,int *protected)
{
    enum { CATALOG_OK=0x043a0080u, CATALOG_MISSING=0x043a0084u, CATALOG_VIRTUAL=0x043a0088u };
    struct {
        z72_u32 id,name;
        unsigned char capacity,attributes;
        unsigned short date[3];
        z72_u32 size,high,tail[10];
    } entry={0};
    z72_u32 physical=0;
    /* The object lookup also returns synthetic records with the requested
     * ID for an absent JPEG/NEF partner. Read the catalogue's physical flag. */
    z72_u32 status=Z72_CARD_CALL(0x105072efu,z72_u32,z72_u32,void *,z72_u32 *)(id,&entry,&physical);
    if (status==CATALOG_MISSING || (status==CATALOG_VIRTUAL && !physical)) return 0;
    if (status!=CATALOG_OK) return -1;
    if (!physical) return 0;
    if (entry.id!=id) return -1;
    *identity=(struct z72_file_identity){entry.date[0]|((z72_u32)entry.date[1]<<16),entry.size,entry.high};
    if (protected) *protected=entry.attributes&1u;
    return 1;
}

#endif
