/* SPDX-License-Identifier: MIT */
#include "reference.h"

enum { KEY_MASK=REFERENCE_BUTTON_MASK|REFERENCE_HOLD };

static int valid(u32 word)
{
    u32 button=composition_button(word);
    return word<(REFERENCE_BUTTON_HIGH<<1) && button<=Z72_F2_BUTTONS &&
        (button || !(word&REFERENCE_HOLD)) &&
        composition_slot(word)<Z72_REFERENCE_SLOTS && composition_opacity(word)<REFERENCE_OPACITIES;
}

static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("REFDEV",0x31464552u,valid);
static int valid_binding(u32 word) { return !(word&~(u32)KEY_MASK) && valid(word); }
static struct extension_settings_file keys=Z72_EXTENSION_SETTINGS("REFKEY",0x3159454bu,valid_binding);
static u32 options=REFERENCE_DEFAULT,binding;

u32 composition_options(void)
{
    return __atomic_load_n(&options,__ATOMIC_ACQUIRE)|__atomic_load_n(&binding,__ATOMIC_ACQUIRE);
}

void composition_apply_options(u32 next)
{
    __atomic_store_n(&options,next&~(u32)KEY_MASK,__ATOMIC_RELEASE);
}

int composition_save(u32 next)
{
    if (!extension_settings_save(&config,next)) return 0;
    composition_apply_options(next);
    return 1;
}

/* Reset custom settings: no boot overlay, default slot and opacity. f2
 * button roles are cleared generically before this runs. In a U mode the
 * save goes to that mode's file, like any other edit made there. */
int composition_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) { composition_set_boot(0); return 1; }
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=composition_options(); return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : REFERENCE_DEFAULT;
    if (phase==Z72_RESET_RESTORE) {
        if (!extension_settings_save(&config,next&~(u32)KEY_MASK)) return 0;
        composition_apply_options(next);
    } else if (!composition_save(next)) return 0;
    /* Restore settings without scheduling a second boot-time overlay. The
     * pending flag is cleared only after the entire transaction succeeds. */
    return 1;
}

int composition_save_binding(u32 next)
{
    next&=KEY_MASK;
    if (next==__atomic_load_n(&binding,__ATOMIC_ACQUIRE)) return 1;
    if (!extension_settings_save(&keys,next)) return 0;
    __atomic_store_n(&binding,next,__ATOMIC_RELEASE);
    return 1;
}

void composition_load_binding(void)
{
    int value=extension_settings_select(&keys);
    if (value<0) value=extension_settings_select(&config);
    __atomic_store_n(&binding,value<0 ? 0 : (u32)value&KEY_MASK,__ATOMIC_RELEASE);
}

static int restore(const u32 *words,u32 count)
{
    (void)count;
    return composition_restore_view((words[0]&~(u32)KEY_MASK)|__atomic_load_n(&binding,__ATOMIC_ACQUIRE));
}

static const u32 defaults[]={REFERENCE_DEFAULT};
const struct extension_settings_profile composition_profiles[]={
    {.file=&config,.defaults=defaults,.count=1,.restore=restore},
    {0},
};
