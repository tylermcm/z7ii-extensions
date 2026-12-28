/* SPDX-License-Identifier: MIT */
#include "highlights.h"
#include "extension_settings.h"

static z72_u32 selected=ZEBRA_DEFAULT;
static int valid(z72_u32 value) { return value<32 && (value&3u)!=3; }
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("ZEBRADEV",0x3152425au,valid);

z72_u32 zebra_settings(void) { return __atomic_load_n(&selected,__ATOMIC_ACQUIRE); }

static void apply(const z72_u32 *words,z72_u32 count)
{
    (void)count;
    __atomic_store_n(&selected,words[0],__ATOMIC_RELEASE);
}

static const z72_u32 defaults[]={ZEBRA_DEFAULT};
static const struct extension_settings_profile profiles[]={
    {.file=&file,.defaults=defaults,.count=1,.apply=apply},
    {0},
};

int zebra_save(z72_u32 pattern,z72_u32 threshold)
{
    if (pattern>2 || threshold>7) return 0;
    return extension_settings_save(&file,pattern|(threshold<<2));
}

static int reset(enum z72_reset_phase phase,z72_u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=zebra_settings(); return 1; }
    const z72_u32 next=phase==Z72_RESET_RESTORE ? state[0] : ZEBRA_DEFAULT;
    if (phase==Z72_RESET_APPLY) return zebra_settings()==next || zebra_save(0,1);
    if (!extension_settings_save(&file,next)) return 0;
    __atomic_store_n(&selected,next,__ATOMIC_RELEASE);
    return 1;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_photo_highlights={
    .setup=&zebra_setup,.prepare_hooks=zebra_menu_ready,.install_hooks=zebra_install,
    .after_live=zebra_live,.before_display_packet=zebra_packet_update,.consume_secondary_packet=zebra_packet_cancel,
    .after_secondary_packet=zebra_packet_complete,.settings_profiles=profiles,.reset_custom=reset,
};
