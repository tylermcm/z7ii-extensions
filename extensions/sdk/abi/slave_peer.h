/* SPDX-License-Identifier: MIT */
#ifndef Z72_SLAVE_PEER_H
#define Z72_SLAVE_PEER_H

#include <stdint.h>

/* R5 publishes the relocated slave image after its module entry returns. */
enum {
    Z72_SLAVE_RAM=0xc0000000u, Z72_SLAVE_RAM_BYTES=0x10000000u,
    Z72_SLAVE_ALIAS=0x40000000u, Z72_SLAVE_BOOT_STATE=0xc1017d60u, Z72_SLAVE_MAX_IMAGE=12u<<20
};

struct z72_slave_peer_header {
    uint32_t protocol,version,bytes;
    const void *mailbox;
};

/* The first 52 bytes are the original R5 AF/ISP/JPEG directory. */
enum { ISP_PEER_DIRECTORY_MAGIC=0x49535044u, Z72_SLAVE_WAKE_COMMAND=0x5a373257u };
struct z72_isp_peer_directory {
    struct z72_slave_peer_header subject_af;
    uint32_t marker;
    struct z72_slave_peer_header isp,jpeg;
    uint32_t exception_magic;
    const void *exception;
    uint32_t wake_command;
};
_Static_assert(sizeof(struct z72_isp_peer_directory)==64,"Slave directory must fit the published prefix");

static inline void z72_slave_peer_clean(const volatile void *data,uint32_t bytes)
{
    uint32_t address=(uint32_t)data;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uint32_t i=0;i<bytes;i+=32u)
        __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(address+i) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline void z72_slave_peer_invalidate(const volatile void *data,uint32_t bytes)
{
    uint32_t address=(uint32_t)data;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uint32_t i=0;i<bytes;i+=32u)
        __asm__ volatile("mcr p15,0,%0,c7,c6,1" :: "r"(address+i) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline void *z72_slave_peer_alias(uint32_t local,uint32_t bytes)
{
    if ((local&63u) || bytes>Z72_SLAVE_RAM_BYTES ||
        local-Z72_SLAVE_RAM>Z72_SLAVE_RAM_BYTES-bytes) return 0;
    return (void *)(Z72_SLAVE_ALIAS+local-Z72_SLAVE_RAM);
}

/* Call only after recognizing the R5 master host. Each field has one writer. */
static inline const volatile struct z72_slave_peer_header *z72_slave_peer_image(void)
{
    const volatile struct {
        uint32_t request;
        int status;
        uint32_t image;
    } *state=(const void *)(Z72_SLAVE_ALIAS+Z72_SLAVE_BOOT_STATE-Z72_SLAVE_RAM);
    z72_slave_peer_invalidate(state,sizeof(*state));
    uint32_t request=state->request;
    if ((request&63u) || request-Z72_SLAVE_ALIAS>=Z72_SLAVE_RAM_BYTES || state->status) return 0;
    return z72_slave_peer_alias(state->image,64u);
}

static inline int z72_slave_peer_wake_supported(const volatile struct z72_slave_peer_header *header)
{
    const volatile struct z72_isp_peer_directory *directory=(const volatile void *)header;
    z72_slave_peer_invalidate(directory,sizeof(*directory));
    return directory->marker==ISP_PEER_DIRECTORY_MAGIC &&
           directory->wake_command==Z72_SLAVE_WAKE_COMMAND;
}

/* Master worker only. Firmware may wait for space in the resource-8 ring. */
static inline int z72_slave_peer_notify(void)
{
    return ((int (*)(uint32_t,uint32_t,uint32_t,const void *))0x10388667u)(
        8u,Z72_SLAVE_WAKE_COMMAND,0,0);
}
#endif
