/* SPDX-License-Identifier: MIT */
#include "photo_capture_state.h"
#include "xpan.h"
#include "../live_lut/full_master.h"

static z72_u32 active_area,live_source,playback_ready,nef_ready;

z72_u32 z72_xpan_capture_area(void) { return __atomic_load_n(&active_area,__ATOMIC_ACQUIRE); }
z72_u32 z72_xpan_live_source(void) { return __atomic_load_n(&live_source,__ATOMIC_ACQUIRE); }

int z72_xpan_jpeg_update(void)
{
    if (!playback_ready)
        playback_ready=z72_xpan_jpeg_playback_ready();
    if (!nef_ready && z72_card_peer_active())
        nef_ready=z72_xpan_nef_xmp_ready();
    const z72_u32 tele=z72_xpan_teleconverter();
    const z72_u32 area=tele ? tele : z72_xpan_crop_enabled() ? z72_xpan_selection() : Z72_VIEW_ORIGINAL;
    const z72_u32 previous=z72_xpan_capture_area();
    if (area!=previous && playback_ready && nef_ready && z72_photo_capture_idle() &&
        (!area || full_master_grain_install()) &&
        full_xpan_jpeg_set(area))
        __atomic_store_n(&active_area,area,__ATOMIC_RELEASE);

    z72_u32 packed=0;
    const z72_u32 capture=z72_xpan_capture_area();
    if (area || capture>=Z72_VIEW_COUNT) {
        const struct z72_crop_source *source=z72_crop_image_area(z72_photo_property(0x169eu));
        if (source) packed=source->width|((z72_u32)source->height<<16);
    }
    const int moved=__atomic_exchange_n(&live_source,packed,__ATOMIC_ACQ_REL)!=packed;
    /* A saved shape is drawn before its crop is ready. Only the teleconverter
     * frame waits for it. */
    return moved || (capture!=previous && (capture>=Z72_VIEW_COUNT || previous>=Z72_VIEW_COUNT));
}
