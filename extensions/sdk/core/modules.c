/* SPDX-License-Identifier: MIT */
#include "modules.h"
#include "features.h"
#include "services.h"
#include "extension_settings.h"

typedef z72_u32 u32;
enum { LEGACY_WORDS=2, WORDS=3 };
struct owner { unsigned char id,condition; };
struct module {
    u32 id,legacy_id,condition;
    const unsigned short *labels[3];
};
#include "module_registry.h"

extern __attribute__((visibility("hidden"))) const struct z72_feature *const z72_feature_catalog[Z72_FEATURE_COUNT];
const struct z72_feature *z72_feature_registry[Z72_FEATURE_COUNT];
static struct z72_services services;
const struct z72_services *const z72_services=&services;
static const struct z72_feature unregistered={0};
static u32 pending[WORDS]; /* Set bits disable modules. */
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("MODULES",0x31444f4du,0);

static int valid(const u32 *words,u32 count)
{
    (void)words;
    return count==WORDS || count==LEGACY_WORDS;
}

static int disabled(const u32 *mask,u32 id)
{
    return id && (mask[(id-1)/32]&(1u<<((id-1)%32)));
}

static int available(u32 condition)
{
    if (!condition) return 1;
    for (u32 w=0;w<WORDS;++w)
        if (any_of[condition][w]&~pending[w]) return 1;
    return 0;
}

int z72_feature_registered(u32 index)
{
    return z72_feature_registry[index]!=&unregistered;
}

void z72_modules_register(void)
{
    u32 saved[WORDS]={0};
    u32 count=extension_settings_load_record(&config,saved,WORDS,valid);
    for (u32 w=0;w<WORDS;++w) pending[w]=count==WORDS ? saved[w] : 0;
    if (count==LEGACY_WORDS)
        for (u32 i=0;i<Z72_MODULE_COUNT;++i) {
            u32 bit=modules[i].id-1;
            if (modules[i].legacy_id<=32*LEGACY_WORDS && disabled(saved,modules[i].legacy_id))
                pending[bit/32]|=1u<<(bit%32);
        }

    /* Publish once. Pending changes never modify callbacks on a running camera. */
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        int enabled=!disabled(pending,owners[i].id) && available(owners[i].condition);
        z72_feature_registry[i]=enabled ? z72_feature_catalog[i] : &unregistered;
    }
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[z72_feature_start_order[i]];
        if (feature->register_services) feature->register_services(&services);
    }
}

const unsigned short *z72_module_label(u32 row,u32 language)
{
    return modules[row].labels[language];
}

int z72_module_available_next_boot(u32 row)
{
    return available(modules[row].condition);
}

int z72_module_enabled_next_boot(u32 row)
{
    return z72_module_available_next_boot(row) && !disabled(pending,modules[row].id);
}

static int save_pending(const u32 next[WORDS])
{
    if (!extension_settings_save_record(&config,next,WORDS,valid)) return 0;
    for (u32 w=0;w<WORDS;++w) pending[w]=next[w];
    return 1;
}

int z72_module_toggle_next_boot(u32 row)
{
    if (row>=Z72_MODULE_COUNT || !z72_module_available_next_boot(row)) return 0;
    u32 next[WORDS],bit=modules[row].id-1;
    for (u32 w=0;w<WORDS;++w) next[w]=pending[w];
    next[bit/32]^=1u<<(bit%32);
    return save_pending(next);
}

int z72_modules_set_all_next_boot(int enabled)
{
    u32 next[WORDS],mask[WORDS]={0};
    for (u32 row=0;row<Z72_MODULE_COUNT;++row) {
        u32 bit=modules[row].id-1;
        mask[bit/32]|=1u<<(bit%32);
    }
    for (u32 w=0;w<WORDS;++w)
        next[w]=enabled ? pending[w]&~mask[w] : pending[w]|mask[w];
    return save_pending(next);
}
