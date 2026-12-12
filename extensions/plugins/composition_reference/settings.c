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
void composition_reset_custom(void)
{
    if (composition_save(REFERENCE_DEFAULT)) composition_set_boot(0);
}

void composition_load_settings(void)
{
    int word=extension_settings_select(&config);
    u32 loaded=word>=0 ? (u32)word : REFERENCE_DEFAULT;
    __atomic_store_n(&options,loaded,__ATOMIC_RELEASE);
    if (loaded&REFERENCE_BOOT) composition_set_boot(1);
    else if (composition_button(loaded)) composition_load_selected();
}
