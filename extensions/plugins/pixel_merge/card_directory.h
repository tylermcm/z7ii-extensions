/* SPDX-License-Identifier: MIT */
#ifndef Z72_CARD_DIRECTORY_H
#define Z72_CARD_DIRECTORY_H

#include "card_read.h"

/* C 1.70 directory records, as the native Picture Control list reads them. */
enum { CARD_DIRECTORY_FOLDER=0x10, CARD_DIRECTORY_LABEL=0x08, CARD_DIRECTORY_END=0x043a0084u };
struct directory_entry {
    char alias[14];
    unsigned short name[256];
    unsigned char attributes,remainder[17];
};
_Static_assert(sizeof(struct directory_entry)==0x220,"directory record size");
typedef z72_u32 (*directory_callback)(const struct directory_entry *,z72_u32);

/* The long name, or the 8.3 name when there is no other. 0 if it does not fit or is not ASCII. */
static inline z72_u32 directory_name(const struct directory_entry *entry,char *name,z72_u32 capacity)
{
    const z72_u32 limit=entry->name[0] ? 256 : sizeof(entry->alias);
    for (z72_u32 n=0;n<capacity && n<limit;++n) {
        const z72_u32 c=entry->name[0] ? entry->name[n] : (unsigned char)entry->alias[n];
        if (c>126) return 0;
        name[n]=(char)c;
        if (!c) return n;
    }
    return 0;
}

/* 1: listed, or there is no such directory. 0: the listing failed. The callback makes no
 * file or catalogue calls. */
static inline int directory_list(const char *path,directory_callback callback)
{
    if (!Z72_CARD_CALL(0x104d3ef1u,z72_u32,const char *)(path)) return 1;
    const z72_u32 status=Z72_CARD_CALL(0x104d3e93u,z72_u32,const char *,z72_u32,directory_callback,z72_u32)(
        path,0x27u,callback,0xf00u);
    return status==FS_OK || status==CARD_DIRECTORY_END;
}

#endif
