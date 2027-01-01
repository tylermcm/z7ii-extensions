/* SPDX-License-Identifier: MIT */
#include "delete_hooks.h"
#include "features.h"
#include "playback.h"

typedef z72_u32 u32;
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELEASE)
#define ADDRESS(f) ((u32)(__UINTPTR_TYPE__)(f))
#ifndef DELETE_HOOKS_CALL /* Host tests redirect firmware calls. */
#define DELETE_HOOKS_CALL(a,r,...) ((r (*)(__VA_ARGS__))(__UINTPTR_TYPE__)(a))
#endif
enum { DELETE_OBSERVERS=4 };

static z72_delete_override *delete_override;
static u32 generations[2];
static u32 watched,watch_state=Z72_INLINE_BUSY;

void z72_delete_set_override(z72_delete_override *override) { delete_override=override; }

u32 z72_stock_delete(u32 id,u32 mode,u32 cascade)
{
    const struct z72_delete_observer *observers[DELETE_OBSERVERS];
    u32 tokens[DELETE_OBSERVERS],count=0;
    for (u32 i=0;i<Z72_FEATURE_COUNT && count<DELETE_OBSERVERS;++i) {
        const struct z72_delete_observer *observer=z72_feature_registry[i]->deletes;
        if (!observer) continue;
        observers[count]=observer;
        tokens[count++]=observer->before(id,mode,cascade);
    }
    u32 result=DELETE_HOOKS_CALL(z72_playback_translate(0x1063f28bu),u32,u32,u32)(id,mode);
    while (count) {
        --count;
        observers[count]->after(tokens[count],result);
    }
    return result;
}

static u32 delete_cascading(u32 id,u32 mode)
{
    return delete_override ? delete_override(id,mode,1) : z72_stock_delete(id,mode,1);
}

static u32 delete_plain(u32 id,u32 mode)
{
    return delete_override ? delete_override(id,mode,0) : z72_stock_delete(id,mode,0);
}

int z72_delete_hooks_prepare(void)
{
    /* C 1.70 playback callers of 1063f28a. Operation 9, variants 0 to 3:
     * trash key, Delete Selected, by date and Delete All. */
    static const u32 cascading[]={0x1066eda6u,0x1066ee18u,0x1066ee26u,0x1066ee46u,0x1066ee6eu,
                                  0x1066ee86u,0x1067080au,0x106709b8u,0x10670730u};
    /* Operations 33 and 52 and variant 4: senders not identified. */
    static const u32 plain[]={0x1065fdd6u,0x106700e6u,0x10670b0cu};
    int used=delete_override!=0;
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) used|=z72_feature_registry[i]->deletes!=0;
    if (!used) return 1;
    return z72_playback_patch_calls(cascading,sizeof(cascading)/sizeof(*cascading),ADDRESS(delete_cascading)) &&
        z72_playback_patch_calls(plain,sizeof(plain)/sizeof(*plain),ADDRESS(delete_plain));
}

u32 z72_card_handle(u32 card)
{
    return DELETE_HOOKS_CALL(0x106d3649u,u32,u32)(card);
}

u32 z72_card_generation(u32 card) { return LOAD(generations[card&1u]); }

static void replace_card_catalog(u32 instance,u32 card_handle)
{
    /* These two callers replace/clear the catalogue's backing card.
     * The per-file 041f0001/041f0004 notifications also run on normal writes. */
    for (u32 card=0;card<2;++card)
        if (instance==z72_card_handle(card))
            __atomic_add_fetch(&generations[card],1,__ATOMIC_RELEASE);
    DELETE_HOOKS_CALL(0x1048e9ebu,void,u32,u32)(instance,card_handle);
}

enum z72_inline_result z72_card_watch_install(void)
{
    static const struct z72_inline_site media[]={
        {0x106d2c52u,0xfecaf5bbu,0xa3a4f8dfu,0x100ffdc0u},
        {0x106d2d6eu,0xfe3cf5bbu,0x4628b004u,0x100ffdc8u}
    };
    /* A mismatch is final: each attempt stops the other core. */
    while (LOAD(watch_state)==Z72_INLINE_BUSY) {
        enum z72_inline_result result=z72_inline_call_install(&media[watched],ADDRESS(replace_card_catalog));
        if (result==Z72_INLINE_BUSY) return result;
        if (result!=Z72_INLINE_READY || ++watched==sizeof(media)/sizeof(*media)) STORE(watch_state,result);
    }
    return (enum z72_inline_result)LOAD(watch_state);
}

int z72_card_watch_ready(void) { return LOAD(watch_state)==Z72_INLINE_READY; }
