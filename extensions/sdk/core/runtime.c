/* SPDX-License-Identifier: MIT */
#include "z72.h"

/* Clang lowers aligned structure copies to these Arm EABI entry points. */
void __aeabi_memcpy4(void *dst,const void *src,z72_u32 size)
{
#ifdef Z72_SUBJECT_AF_SLAVE
    unsigned char *out=dst;
    const unsigned char *in=src;
    for (z72_u32 i=0;i<size;++i) out[i]=in[i];
#else
    ((void *(*)(void *,const void *,z72_u32))0x10360facu)(dst,src,size);
#endif
}
void __aeabi_memcpy8(void *dst,const void *src,z72_u32 size)
    __attribute__((alias("__aeabi_memcpy4")));

void __aeabi_memclr8(void *ptr,z72_u32 size)
{
    volatile unsigned char *out=ptr;
    for (z72_u32 i=0;i<size;++i) out[i]=0;
}

void __aeabi_memclr4(void *ptr,z72_u32 size)
    __attribute__((alias("__aeabi_memclr8")));
