/* SPDX-License-Identifier: MIT */
#include "reference.h"
#include "extension_settings.h"

static int valid(u32 word)
{
    u32 button=composition_button(word);
    return word<(REFERENCE_BUTTON_HIGH<<1) && button<=Z72_F2_BUTTONS &&
        (button || !(word&REFERENCE_HOLD)) &&
        composition_slot(word)<Z72_REFERENCE_SLOTS && composition_opacity(word)<REFERENCE_OPACITIES;
}

static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("REFDEV",0x31464552u,valid);
static u32 options=REFERENCE_DEFAULT;

u32 composition_options(void)
{
    return __atomic_load_n(&options,__ATOMIC_ACQUIRE);
}

int composition_save(u32 next)
{
    if (next==composition_options()) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    __atomic_store_n(&options,next,__ATOMIC_RELEASE);
    return 1;
}

/* Reset custom settings: no boot overlay, default slot and opacity. f2
 * button roles are cleared generically before this runs. */
int composition_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) { composition_set_boot(0); return 1; }
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=composition_options(); return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : REFERENCE_DEFAULT;
    if (phase==Z72_RESET_RESTORE) {
        if (!extension_settings_save(&config,next)) return 0;
        __atomic_store_n(&options,next,__ATOMIC_RELEASE);
    } else if (!composition_save(next)) return 0;
    /* Restore settings without scheduling a second boot-time overlay. The
     * pending flag is cleared only after the entire transaction succeeds. */
    return 1;
}

void composition_load_settings(void)
{
    int word=extension_settings_select(&config);
    u32 loaded=word>=0 ? (u32)word : REFERENCE_DEFAULT;
    __atomic_store_n(&options,loaded,__ATOMIC_RELEASE);
    if (loaded&REFERENCE_BOOT) composition_set_boot(1);
    else if (composition_button(loaded)) composition_load_selected();
}
