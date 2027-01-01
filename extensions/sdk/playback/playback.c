/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "services.h"
#include "playback.h"
#include "playback_shadow.h"
#include "delete_hooks.h"

static int has_playback,has_catalog;
static z72_u32 stub_offset;

z72_u32 z72_playback_translate(z72_u32 address) { return translate(address); }

int z72_playback_patch_call(z72_u32 site,z72_u32 target)
{
    return z72_playback_patch_calls(&site,1,target);
}

int z72_playback_patch_calls(const z72_u32 *sites,z72_u32 count,z72_u32 target)
{
    if (stub_offset>sizeof(native_code)-8u) return 0;
    z72_u32 stub=(z72_u32)native_code+stub_offset;
    write_stub(stub,target);
    for (z72_u32 i=0;i<count;++i) {
        z72_u32 site=sites[i];
        if ((site&1u) || site<FILTER_NATIVE_START || site-FILTER_NATIVE_START>FILTER_NATIVE_BYTES-4u) return 0;
        branch(translate(site),stub,1);
    }
    stub_offset+=8;
    return 1;
}

static z72_u32 playback_target(z72_u32 site,z72_u32 target)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_playback_client *client=z72_feature_registry[i]->playback;
        if (client && client->target) target=client->target(site,target);
    }
    return has_catalog ? z72_catalog_client.target(site,target) : target;
}

static void playback_dispatch(const z72_u32 *message)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        if (feature->before_playback) feature->before_playback();
    }
    if (has_catalog) z72_catalog_snapshot();
    ((void (*)(const z72_u32 *))translate(PLAYBACK_TASK_STOCK))(message);
}

int z72_playback_prepare(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        has_playback |= z72_feature_registry[i]->playback!=0 || z72_feature_registry[i]->deletes!=0;
    has_catalog=z72_services->filter_value || z72_services->burst_snapshot;
    has_playback |= has_catalog;
    if (!has_playback) return 1;
    if (*(volatile z72_u32 *)PLAYBACK_TASK_SLOT!=PLAYBACK_TASK_STOCK || playback_shadow_prepare(playback_target)) return 0;
    stub_offset=FILTER_NATIVE_BYTES+sizeof(filter_branches)/sizeof(*filter_branches)*8u;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_playback_client *client=z72_feature_registry[i]->playback;
        if (client && !client->configure()) return 0;
    }
    if (has_catalog && !z72_catalog_client.configure()) return 0;
    /* After the clients: one of them may take over the delete calls. */
    if (!z72_delete_hooks_prepare()) return 0;
    playback_shadow_sync();
    return 1;
}

void z72_playback_publish(void)
{
    if (has_playback) __atomic_store_n((volatile z72_u32 *)PLAYBACK_TASK_SLOT,(z72_u32)playback_dispatch,__ATOMIC_RELEASE);
}
