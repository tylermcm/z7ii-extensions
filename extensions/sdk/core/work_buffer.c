/* SPDX-License-Identifier: MIT */
#include "work_buffer.h"

extern unsigned char __module_base[] __attribute__((visibility("hidden")));
extern unsigned char __memory_end[] __attribute__((visibility("hidden")));

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { SLOTS=32, NATIVE_RESERVE=2u<<20 };

/* Match the card loader that actually relocated this image. Never lend
 * the read staging section, even if its mapping matches the private RAM. */
static u32 local_end(void)
{
    switch ((u32)__module_base) {
    case 0xac200000u: return 0xaf100000u;
    case 0xad000000u: return 0xae000000u;
    default: return 0;
    }
}

struct allocation {
    struct z72_buffer *owner;
    u32 start,end;
};
static struct allocation slots[SLOTS];
static u32 allocating;

static int mapped(u32 start,u32 end)
{
    const volatile u32 *table=(const void *)0xb2b74000u;
    for (u32 page=start>>20;page<=(end-1)>>20;++page)
        if (table[page]!=((page<<20)|0x14426u)) return 0;
    return 1;
}

static int valid(const struct z72_buffer *buffer,u32 bytes,u32 alignment)
{
    return buffer && !buffer->data && bytes && alignment>=64u && alignment<=(1u<<20) &&
           !(alignment&(alignment-1u)) && bytes<=0xffffffffu-(alignment-1u);
}

/* Serialize first-fit placement without waiting on a preempted task.
 * Releases only clear the owner, so a concurrent release can leave a gap
 * unused this time but cannot move an extent during the scan. */
int z72_buffer_acquire_local(struct z72_buffer *buffer,u32 bytes,u32 alignment,u32 keep)
{
    if (!valid(buffer,bytes,alignment)) return 0;
    u32 end=local_end();
    if (keep>=end) return 0;
    end-=keep;
    u32 mask=alignment-1u,start=((u32)__memory_end+mask)&~mask;
    bytes=(bytes+63u)&~63u;
    u32 idle=0;
    if (start<=(u32)__module_base || start>=end || bytes>end-start ||
        !__atomic_compare_exchange_n(&allocating,&idle,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) return 0;
    struct allocation *free_slot=0;
    while (start<end && bytes<=end-start) {
        u32 next=start;
        for (u32 i=0;i<SLOTS;++i) {
            struct allocation *slot=&slots[i];
            if (!__atomic_load_n(&slot->owner,__ATOMIC_ACQUIRE)) {
                free_slot=slot;
            } else if (slot->start<start+bytes && slot->end>next) next=slot->end;
        }
        if (next!=start) { start=(next+mask)&~mask;continue; }
        if (!free_slot || !mapped(start,start+bytes)) break;
        free_slot->start=start;
        free_slot->end=start+bytes;
        *buffer=(struct z72_buffer){(unsigned char *)start,free_slot,Z72_BUFFER_LOCAL};
        __atomic_store_n(&free_slot->owner,buffer,__ATOMIC_RELEASE);
        break;
    }
    __atomic_store_n(&allocating,0,__ATOMIC_RELEASE);
    return buffer->data!=0;
}

int z72_buffer_acquire_native(struct z72_buffer *buffer,u32 bytes,u32 alignment,u32 pool,u32 keep)
{
    if (!valid(buffer,bytes,alignment) || pool>1u) return 0;
    u32 mask=alignment-1u,request=bytes+mask;
    u32 id=*(volatile u32 *)(0xb1f7cbacu+20u*pool),info[4];
    if ((int)id<=0 || CALL(0x10104788u,int,u32,u32 *)(id,info) || info[1] ||
        info[3]<request || info[2]<request || info[2]-request<keep) return 0;
    void *raw=CALL(0x1034fe31u,void *,u32,u32)(request,pool);
    if (!raw) return 0;
    *buffer=(struct z72_buffer){(unsigned char *)(((u32)raw+mask)&~mask),raw,
                                pool ? Z72_BUFFER_HEAP : Z72_BUFFER_GENERAL};
    return 1;
}

int z72_buffer_acquire(struct z72_buffer *buffer,u32 bytes,u32 flags)
{
    if (flags!=Z72_NATIVE_ONLY) {
        if (flags!=Z72_LOCAL_ONLY && flags!=Z72_ALLOW_NATIVE) return 0;
        if (z72_buffer_acquire_local(buffer,bytes,64u,0)) return 1;
        if (flags==Z72_LOCAL_ONLY) return 0;
    }
    return z72_buffer_acquire_native(buffer,bytes,64u,1u,NATIVE_RESERVE) ||
           z72_buffer_acquire_native(buffer,bytes,64u,0u,NATIVE_RESERVE);
}

void z72_buffer_release(struct z72_buffer *buffer)
{
    if (!buffer || !buffer->data) return;
    if (buffer->source==Z72_BUFFER_LOCAL) {
        struct allocation *slot=buffer->owner;
        struct z72_buffer *owner=buffer;
        if (!__atomic_compare_exchange_n(&slot->owner,&owner,0,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED)) return;
    } else CALL(0x1034fe7fu,void,void *)(buffer->owner);
    *buffer=(struct z72_buffer){0};
}
