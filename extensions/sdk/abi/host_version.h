/* SPDX-License-Identifier: MIT */
#ifndef Z72_HOST_VERSION_H
#define Z72_HOST_VERSION_H
#include "z72.h"

static inline z72_u32 z72_host_code_hash(z72_u32 size)
{
    const volatile unsigned char *code=(const volatile unsigned char *)0x12497b78u;
    z72_u32 hash=2166136261u;
    /* FNV-1a over the appended host code, excluding the member CRC. */
    for (z72_u32 i=0;i<size;++i) hash=(hash^code[i])*16777619u;
    return hash;
}

static inline z72_u32 z72_host_copy_size(void)
{
    const volatile z72_u32 *hook=(const volatile z72_u32 *)0x1044e010u;
    if (hook[0]!=0xf000f8dfu || hook[1]!=0x12497b79u)
        return 0;
    return *(const volatile z72_u32 *)0x1002c020u;
}

static inline int z72_is_release_r4(z72_u32 copy_size)
{
    return copy_size==0xaedc0u && z72_host_code_hash(2316u)==0xb1473216u;
}

static inline int z72_is_host_r51(void)
{
    return z72_host_code_hash(3820u)==0x5e6a69a5u;
}

enum { Z72_LOAD_SLOT_UNKNOWN=-1, Z72_LOAD_SLOT_CFB, Z72_LOAD_SLOT_SD };

/* The streaming r4 hosts share this diagnostic layout. */
static inline int z72_r4_load_slot(void)
{
    const volatile z72_u32 *anchor=(const volatile z72_u32 *)0xb18aedb8u;
    const z72_u32 state=anchor[0];
    if (state && !(state&3u) && (state^anchor[1])==~0u) {
        /* The worker records the slot before calling the module entry. */
        const volatile z72_u32 *diagnostics=(const volatile z72_u32 *)(state+48u);
        enum { VERSION, SIZE, SLOT=7, ATTEMPTS };
        if (diagnostics[VERSION]==1u && diagnostics[SIZE]==144u && diagnostics[ATTEMPTS]) {
            const z72_u32 slot=diagnostics[SLOT];
            if (slot<=Z72_LOAD_SLOT_SD) return (int)slot;
        }
    }
    return Z72_LOAD_SLOT_UNKNOWN;
}

enum z72_host_revision {
    Z72_HOST_UNKNOWN, Z72_HOST_R1, Z72_HOST_R2, Z72_HOST_R3,
    Z72_HOST_R4, Z72_HOST_R4_DEV, Z72_HOST_R4_CFB, Z72_HOST_R5
};

static inline enum z72_host_revision z72_host_detect(void)
{
    const z72_u32 size=z72_host_copy_size();
    if (size==0xaedb8u) {
        if (z72_host_code_hash(1664u)==0x52f92a4du) return Z72_HOST_R1;
        if (z72_host_code_hash(1676u)==0xd67cce8bu) return Z72_HOST_R2;
    } else if (size==0xaedc0u) {
        if (z72_host_code_hash(1668u)==0x53d71e97u) return Z72_HOST_R3;
        if (z72_is_release_r4(size)) return Z72_HOST_R4;
        if (z72_host_code_hash(1848u)==0xce8202c0u) return Z72_HOST_R4_CFB;
        if (z72_host_code_hash(2604u)==0x902ef339u) return Z72_HOST_R4_DEV;
        if (z72_host_code_hash(3236u)==0x638b83f7u) return Z72_HOST_R5;
        if (z72_is_host_r51()) return Z72_HOST_R5;
    }
    return Z72_HOST_UNKNOWN;
}

/* Only known SD-only hosts have an implicit slot. The intermediate CFB
 * build tries both volumes but does not record which file it opened. */
static inline int z72_host_load_slot(void)
{
    switch (z72_host_detect()) {
    case Z72_HOST_R1: case Z72_HOST_R2: case Z72_HOST_R3: return Z72_LOAD_SLOT_SD;
    case Z72_HOST_R4: case Z72_HOST_R4_DEV: case Z72_HOST_R5: return z72_r4_load_slot();
    default: return Z72_LOAD_SLOT_UNKNOWN;
    }
}

static inline const unsigned short *z72_r4_host_label(void)
{
    const int slot=z72_r4_load_slot();
    if (slot==Z72_LOAD_SLOT_SD) return u"Host: 1.70-r4 | BIN: SD";
    if (slot==Z72_LOAD_SLOT_CFB) return u"Host: 1.70-r4 | BIN: CFB";
    return u"Host: 1.70-r4 | BIN: unknown";
}

static inline const unsigned short *z72_r5_host_label(void)
{
    const int slot=z72_r4_load_slot();
    if (z72_is_host_r51()) {
        if (slot==Z72_LOAD_SLOT_SD) return u"Host: 1.70-r5.1 | BIN: SD";
        if (slot==Z72_LOAD_SLOT_CFB) return u"Host: 1.70-r5.1 | BIN: CFB";
        return u"Host: 1.70-r5.1 | BIN: unknown";
    }
    if (slot==Z72_LOAD_SLOT_SD) return u"Host: 1.70-r5 | BIN: SD";
    if (slot==Z72_LOAD_SLOT_CFB) return u"Host: 1.70-r5 | BIN: CFB";
    return u"Host: 1.70-r5 | BIN: unknown";
}

static inline const unsigned short *z72_host_version_label(void)
{
    switch (z72_host_detect()) {
    case Z72_HOST_R1: return u"Host: 1.70-r1";
    case Z72_HOST_R2: return u"Host: 1.70-r2";
    case Z72_HOST_R3: return u"Host: 1.70-r3";
    case Z72_HOST_R4: return z72_r4_host_label();
    case Z72_HOST_R4_DEV: return u"Host: 1.70-r4 dev";
    case Z72_HOST_R4_CFB: return u"Host: 1.70-r4 CFB";
    case Z72_HOST_R5: return z72_r5_host_label();
    default: return u"Host: unknown";
    }
}
#endif
