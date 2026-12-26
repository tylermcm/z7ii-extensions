/* SPDX-License-Identifier: MIT */
#include "photo_capture_hooks.h"
#include "photo_capture_state.h"
#include "xpan.h"
#include "../live_lut/full_master.h"
#ifdef Z72_DATE_STAMP
#include "../date_stamp/stamp.h"
#endif

static z72_u32 active_area,live_source,playback_ready,nef_ready;

z72_u32 z72_xpan_capture_area(void) { return __atomic_load_n(&active_area,__ATOMIC_ACQUIRE); }
z72_u32 z72_xpan_live_source(void) { return __atomic_load_n(&live_source,__ATOMIC_ACQUIRE); }

/* Both processors read the crop when they encode or tag a file, which can be
 * well after the shutter is idle again. Pictures waiting in the buffer must
 * keep the crop they were framed with, so the teleconverter changes it only
 * after the camera has been quiet for a while. Zero means nothing taken yet. */
enum { DRAIN_MS=2000 };
static z72_u32 last_activity;

static z72_u32 clock_ms(void) { return ((z72_u32 (*)(void))0x1062e59du)(); }
static void note_activity(void)
{
    const z72_u32 now=clock_ms();
    __atomic_store_n(&last_activity,now ? now : ~0u,__ATOMIC_RELEASE);
}

int z72_xpan_photos_finished(void)
{
    const z72_u32 last=__atomic_load_n(&last_activity,__ATOMIC_ACQUIRE);
    if (!last) return 1;
    if (clock_ms()-last<=DRAIN_MS) return 0;
    /* Forget it, so that a wrapped clock cannot bring the wait back. A notice
     * that arrives meanwhile stays. */
    z72_u32 seen=last;
    return __atomic_compare_exchange_n(&last_activity,&seen,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

static z72_u32 file_written(z72_u32 event,z72_u32 argument)
{
    (void)argument;
    if (event==0x041b0030u || event==0x041b0090u || event==0x041b0095u) note_activity();
    return 0;
}

static z72_u32 image_done(z72_u32 event,z72_u32 argument)
{
    (void)argument;
    if (event==0x041f0002u) note_activity();
    return 0;
}

const struct z72_photo_capture_events z72_xpan_photo_events={
    .notices={
        [Z72_PHOTO_FILE_NOTICE]={.before=file_written},
        [Z72_PHOTO_IMAGE_NOTICE]={.before=image_done}
    }
};

void z72_xpan_jpeg_update(void)
{
    if (!playback_ready)
        playback_ready=z72_xpan_jpeg_playback_ready();
    if (!nef_ready && z72_card_peer_active())
        nef_ready=z72_xpan_nef_xmp_ready();
    const z72_u32 tele=z72_xpan_teleconverter();
    const z72_u32 area=tele ? tele : z72_xpan_crop_enabled() ? z72_xpan_selection() : Z72_VIEW_ORIGINAL;
    const z72_u32 previous=z72_xpan_capture_area();
    const int idle=z72_photo_capture_idle();
    if (!idle || full_jpeg_activity()!=FULL_JPEG_IDLE) note_activity();
    const int quiet=(area<Z72_VIEW_COUNT && previous<Z72_VIEW_COUNT) || z72_xpan_photos_finished();
    if (area!=previous && playback_ready && nef_ready && idle && quiet &&
        (!area || full_master_grain_install()) &&
        full_xpan_jpeg_set(area))
        __atomic_store_n(&active_area,area,__ATOMIC_RELEASE);
#ifdef Z72_DATE_STAMP
    /* The date stamp owns the preview hook. If it is missing, only playback
     * shows the whole picture, so it does not hold back the crop. */
    if (tele && idle) z72_stamp_master_preview_install();
#endif

    z72_u32 packed=0;
    const z72_u32 capture=z72_xpan_capture_area();
    /* A teleconverter crop counts from the moment it is in use, not from the
     * button press, or the frame would be drawn again for nothing. */
    if (capture>=Z72_VIEW_COUNT || (z72_xpan_crop_enabled() && z72_xpan_selection())) {
        const struct z72_crop_source *source=z72_crop_image_area(z72_photo_property(0x169eu));
        if (source) packed=source->width|((z72_u32)source->height<<16);
    }
    __atomic_store_n(&live_source,packed,__ATOMIC_RELEASE);
}
