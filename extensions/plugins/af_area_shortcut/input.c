/* SPDX-License-Identifier: MIT */
#include "shortcut.h"
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

static volatile z72_u32 af_shortcut_pending;

static void af_shortcut_input(z72_u32 packet)
{
    af_hold_input(packet);
    /* The input callback precedes the GUI task. Capture only; never change
     * properties or write the CFG here. Native assignment None still reaches
     * this callback. +10/+38/+24 are press edges, not the held-state words. */
    if (!z72_f2_photo_context())
        __atomic_store_n(&af_shortcut_pending,0,__ATOMIC_RELEASE);
    else if (packet) {
        z72_u32 pressed=0;
        for (z72_u32 i=0;i<Z72_F2_BUTTONS;++i)
            if (af_shortcut_target(i) && z72_f2_pressed(packet,i)) pressed|=1u<<i;
        if (pressed) __atomic_fetch_or(&af_shortcut_pending,pressed,__ATOMIC_RELEASE);
    }
}

/* Called on the existing GUI task before its native snapshot/layout pass.
 * Rendering congestion may defer a request; leaving photo live view cancels
 * it, so a menu, playback or movie transition cannot apply a stale shortcut. */
static void af_shortcut_update(void)
{
    af_hold_update();
    if (!__atomic_load_n(&af_shortcut_pending,__ATOMIC_ACQUIRE)) return;
    if (!z72_f2_photo_context()) {
        __atomic_store_n(&af_shortcut_pending,0,__ATOMIC_RELEASE);
        return;
    }
    if (CALL(0x106355a1u,z72_u32,void)()) return;
    z72_u32 pending=__atomic_exchange_n(&af_shortcut_pending,0,__ATOMIC_ACQ_REL);
    if (CALL(0x10580591u,z72_u32,z72_u32,z72_u32)(0x44,0)) return;
    for (z72_u32 i=0;i<Z72_F2_BUTTONS;++i) {
        if (!(pending&(1u<<i))) continue;
        z72_u32 target=z72_f2_active_target(&af_action,i);
        if (!target) continue;
        z72_photo_af_select(target);
        return;
    }
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_af_area_shortcut={
    .f2=&af_action,.load_settings=af_shortcut_load,
    .resources=&af_hold_resources,.diagnostics=&af_hold_diagnostics,
    .observe_raw_input=af_hold_raw,.observe_input=af_shortcut_input,.update_live=af_shortcut_update
};
