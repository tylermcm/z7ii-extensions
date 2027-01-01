/* SPDX-License-Identifier: MIT */
#include "inline_call.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(volatile unsigned short *)(a))

enum { EXEC_BASE=0x10000000u, WRITE_BASE=0xbaa00000u, CODE_BYTES=0x900000u,
       TABLE=0xb2b74000u, LOAD_PC=0xf000f8dfu, SPIN_LIMIT=600000u };
enum { WAITING=1, PARKED, RELEASE, FINISHED };
static u32 busy,sequence,state,peer_ready;
static const struct z72_inline_site property_reader={
    .site=0x101017d8u,.original=0x460cb538u,.continuation=0x60212100u
};
static u32 property_reader_target,property_reader_slot;

/* The first resident image supplies the page and its coarse table. The card
 * loader and main image share the lock and never recycle a published slot.
 * Their bases are only 64-byte aligned, so align within permanent BSS. */
enum { ISLAND=0x0ff00000u, PAGE=4096, POOL_TAG=0x3149535au };
struct island_pool {
    struct { u32 instruction,target; } slots[PAGE/8];
    u32 leaves[256];
    u32 tag,lock;
};
static _Alignas(64) unsigned char storage[sizeof(struct island_pool)+PAGE-64];
#define DESCRIPTOR WORD(TABLE+4u*(ISLAND>>20))

static u32 core_id(void)
{
    u32 value;
    __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(value));
    return value&255u;
}

static u32 mask_interrupts(void)
{
    u32 saved;
    __asm__ volatile("mrs %0,cpsr\n cpsid if\n isb sy" : "=r"(saved) :: "memory");
    return saved;
}

static void restore_interrupts(u32 saved)
{
    __asm__ volatile("msr cpsr_c,%0\n isb sy" :: "r"(saved) : "memory");
}

static int code_table(void)
{
    u32 ttbr,ttbcr,sctlr,dacr;
    __asm__ volatile("mrc p15,0,%0,c2,c0,0\n mrc p15,0,%1,c2,c0,2\n"
                     "mrc p15,0,%2,c1,c0,0\n mrc p15,0,%3,c3,c0,0"
                     : "=r"(ttbr),"=r"(ttbcr),"=r"(sctlr),"=r"(dacr));
    return !ttbcr && (ttbr&~0x3fffu)==TABLE && (sctlr&0x10000001u)==1u && (dacr&12u)==4u;
}

static u32 alias(u32 address) { return WRITE_BASE+address-EXEC_BASE; }

static int mapped(u32 address)
{
    if (address<EXEC_BASE || address>=EXEC_BASE+CODE_BYTES) return 0;
    const volatile u32 *table=(const volatile u32 *)TABLE;
    u32 physical=alias(address)&~0xfffffu;
    return table[address>>20]==(physical|0xc426u) &&
           table[physical>>20]==(physical|0x14426u);
}

static void sync_fetch(void)
{
    u32 zero=0;
    __asm__ volatile("dsb sy\n mcr p15,0,%0,c7,c5,0\n mcr p15,0,%0,c7,c5,6\n dsb sy\n isb sy"
                     :: "r"(zero) : "memory");
}

static void publish(u32 address,u32 bytes)
{
    /* A halfword-aligned Thumb-2 entry can straddle two cache lines. */
    for (u32 line=address&~31u;line<address+bytes;line+=32u)
        __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
    sync_fetch();
}

static int resident(u32 base)
{
    /* Only the card image's private RAM and the resident loader's RTOS RAM. */
    if (!((base>=0xac200000u && base<=0xaf100000u-sizeof(struct island_pool)) ||
          (base>=0xb2c00000u && base<=0xb5f00000u-sizeof(struct island_pool)))) return 0;
    for (u32 section=base>>20;section<=((base+sizeof(struct island_pool)-1u)>>20);++section)
        if (WORD(TABLE+4u*section)!=((section<<20)|0x14426u)) return 0;
    return 1;
}

static struct island_pool *active_pool(void)
{
    u32 descriptor=DESCRIPTOR;
    if ((descriptor&0xfffu)!=0x21u) return 0;
    u32 base=(descriptor&~0xfffu)-PAGE;
    if (!resident(base)) return 0;
    struct island_pool *pool=(void *)base;
    if (pool->tag!=POOL_TAG || pool->leaves[0]!=(base|0x716u)) return 0;
    u32 physical;
    __asm__ volatile("mcr p15,0,%1,c7,c8,0\n isb sy\n mrc p15,0,%0,c7,c4,0"
                     : "=r"(physical) : "r"(ISLAND) : "memory");
    return (physical&0xfffff001u)==base ? pool : 0;
}

static struct island_pool *prepare_pool(int install)
{
    u32 previous=DESCRIPTOR;
    if (!install || (previous && previous!=ISLAND)) return active_pool();
    u32 base=((u32)storage+PAGE-1u)&~(PAGE-1u);
    if (!resident(base)) return 0;
    struct island_pool *pool=(void *)base;
    /* Only a freshly zeroed image may claim the original fault descriptor. */
    if (pool->tag) return 0;
    pool->tag=POOL_TAG;
    pool->leaves[0]=base|0x716u;
    publish(base,sizeof(*pool));
    if (!__atomic_compare_exchange_n(&DESCRIPTOR,&previous,(u32)pool->leaves|0x21u,
                                     0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return active_pool();
    __asm__ volatile("mcr p15,0,%0,c7,c10,1\n dsb sy\n mcr p15,0,%1,c8,c3,3\n dsb sy\n"
                     "mcr p15,0,%2,c7,c1,0\n dsb sy\n isb sy"
                     :: "r"(&DESCRIPTOR),"r"(ISLAND),"r"(0u) : "memory");
    return active_pool();
}

static u32 find_slot(struct island_pool *pool,u32 target,int install)
{
    for (u32 i=0;i<PAGE/8;++i) {
        u32 address=ISLAND+i*8u;
        volatile u32 *slot=&pool->slots[i].instruction;
        if (!*slot) {
            if (!install || pool->slots[i].target) return 0;
            pool->slots[i].target=target;
            *slot=LOAD_PC;
            publish((u32)slot,8);
        }
        if (*slot!=LOAD_PC) return 0;
        if (pool->slots[i].target==target)
            return WORD(address)==LOAD_PC && WORD(address+4u)==target ? address : 0;
    }
    return 0;
}

static int change(u32 previous,u32 next)
{
    return __atomic_compare_exchange_n(&state,&previous,next,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

static void park_peer(void *argument)
{
    u32 saved=mask_interrupts(),token=(u32)argument;
    peer_ready=code_table() ? (u32)active_pool() : 0;
    if (change(token|WAITING,token|PARKED)) {
        while (__atomic_load_n(&state,__ATOMIC_ACQUIRE)==(token|PARKED)) {}
        sync_fetch();
        __atomic_store_n(&state,token|FINISHED,__ATOMIC_RELEASE);
    }
    restore_interrupts(saved);
}

static int park(u32 token)
{
    u32 core=core_id();
    if (core>=2 || ((u32 (*)(void))0x1011ff88u)()!=(1u<<(core^1u))) return 0;
    __atomic_store_n(&state,token|WAITING,__ATOMIC_RELEASE);
    /* The native sender waits for acceptance. The callback remains parked
     * until the writer completes publication or rolls back. */
    ((void (*)(void (*)(void *),void *,u32,u32))0x1011fec0u)(park_peer,(void *)token,0,0);
    for (u32 i=0;i<SPIN_LIMIT;++i)
        if (__atomic_load_n(&state,__ATOMIC_ACQUIRE)==(token|PARKED)) return 1;
    return !change(token|WAITING,0);
}

static u32 branch(u32 site,u32 destination,int link)
{
    u32 delta=destination-site-4,sign=(delta>>24)&1u;
    return (0xf000u|(sign<<10)|((delta>>12)&0x3ffu)) |
        (((link ? 0xd000u : 0x9000u)|((1u^((delta>>23)&1u)^sign)<<13)|((1u^((delta>>22)&1u)^sign)<<11)|
          ((delta>>1)&0x7ffu))<<16);
}

static u32 code_word(u32 address)
{
    if (!(address&3u)) return WORD(address);
    return (u32)HALF(address)|((u32)HALF(address+2u)<<16);
}

static int same(u32 address,u32 value)
{
    return code_word(address)==value && code_word(alias(address))==value;
}

static void write_site(u32 address,u32 value)
{
    u32 writable=alias(address);
    /* Both cores are in the patch transaction, with interrupts masked. */
    if (writable&3u) {
        HALF(writable)=(unsigned short)value;
        HALF(writable+2u)=(unsigned short)(value>>16);
    } else {
        WORD(writable)=value;
    }
    publish(writable,4);
}

enum inline_kind { CALL, ENTRY, REPLACE };

static enum z72_inline_result modify(const struct z72_inline_site *patch,u32 target,int install,enum inline_kind kind)
{
    const u32 site=patch->site;
    const u32 branch_kind=patch->original&0xd000f800u;
    const int narrow_prologue=(patch->original&0xff00ff00u)==0x4600b500u;
    if (!(target&1u) || (site&1u) || !code_table() ||
        !mapped(site) || !mapped(site+7u) ||
        (kind==CALL && branch_kind!=0xd000f000u) ||
        (kind==ENTRY && (patch->original&0xffffu)!=0xe92du && branch_kind!=0x9000f000u && !narrow_prologue))
        return Z72_INLINE_MISMATCH;

    if (__atomic_exchange_n(&busy,1,__ATOMIC_ACQUIRE)) return Z72_INLINE_BUSY;
    struct island_pool *pool=prepare_pool(install);
    if (!pool || __atomic_exchange_n(&pool->lock,1,__ATOMIC_ACQUIRE)) {
        __atomic_store_n(&busy,0,__ATOMIC_RELEASE);
        return pool ? Z72_INLINE_BUSY : Z72_INLINE_MISMATCH;
    }
    u32 saved=mask_interrupts();
    u32 token=(++sequence)<<3;
    enum z72_inline_result result=Z72_INLINE_BUSY;
    if (park(token)) {
        result=Z72_INLINE_MISMATCH;
        if (peer_ready==(u32)pool && active_pool()==pool && mapped(site) && mapped(site+7u) &&
            same(site+4u,patch->continuation) && (!install || same(site,patch->original))) {
            u32 island=find_slot(pool,target,install);
            u32 redirect=branch(site,island,kind==CALL);
            u32 previous=install ? patch->original : redirect;
            u32 next=install ? redirect : patch->original;
            if (island && same(site,previous)) {
                if (patch==&property_reader && install) {
                    property_reader_slot=island;
                    __atomic_store_n(&property_reader_target,target,__ATOMIC_RELEASE);
                }
                write_site(site,next);
                if (same(site,next)) result=Z72_INLINE_READY;
                else write_site(site,previous);
            }
        }
        /* The branch island lives with the callback. A peer interrupted
         * after taking the branch can still finish it after restoration. */
        __atomic_store_n(&state,token|RELEASE,__ATOMIC_RELEASE);
        while (__atomic_load_n(&state,__ATOMIC_ACQUIRE)!=(token|FINISHED)) {}
    }
    restore_interrupts(saved);
    __atomic_store_n(&pool->lock,0,__ATOMIC_RELEASE);
    __atomic_store_n(&busy,0,__ATOMIC_RELEASE);
    return result;
}

enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,1,CALL);
}

enum z72_inline_result z72_inline_call_restore(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,0,CALL);
}

enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,1,ENTRY);
}

enum z72_inline_result z72_inline_entry_restore(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,0,ENTRY);
}

enum z72_inline_result z72_inline_replace_install(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,1,REPLACE);
}

enum z72_inline_result z72_inline_replace_restore(const struct z72_inline_site *site,u32 target)
{
    return modify(site,target,0,REPLACE);
}

enum z72_inline_result z72_property_reader_hook_install(u32 target)
{
    return z72_inline_entry_install(&property_reader,target);
}

int z72_property_reader_ready(void)
{
    const u32 entry=code_word(property_reader.site);
    if (code_word(property_reader.site+4u)!=property_reader.continuation) return 0;
    if (entry==property_reader.original) return 1;
    const u32 target=__atomic_load_n(&property_reader_target,__ATOMIC_ACQUIRE);
    const u32 slot=property_reader_slot;
    return (target&1u) && entry==branch(property_reader.site,slot,0) && code_table() && active_pool() &&
           code_word(slot)==LOAD_PC && code_word(slot+4u)==target;
}
