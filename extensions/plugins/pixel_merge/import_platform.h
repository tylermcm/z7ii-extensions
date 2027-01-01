/* SPDX-License-Identifier: MIT */
/* Camera services of import.c that the host tests replace. */
#ifndef MERGE_IMPORT_PLATFORM
#define MERGE_IMPORT_PLATFORM

#include "photo_capture_state.h"
#include "pixel_merge.h"
#include "photo_capture_hooks.h"
#include "features.h"
#include "shutter_input.h"

enum {
    IMPORT_SHOOTING_MODE=0xb25519b8u, IMPORT_CARD_WRITES=0xb18698e8u,
    IMPORT_AF_BUSY=0xb23f7edcu, IMPORT_AF_DRIVE=0xb18698f4u,
    IMPORT_HALF_PRESS=0x58, IMPORT_FULL_PRESS=0x59,
    IMPORT_USB_STATE=0x2600, IMPORT_USB_HOST=1
};

static inline z72_u32 import_usb_state(void) { return z72_photo_property(IMPORT_USB_STATE); }

/* 0 when an import may run, else the first reason against it. */
static inline z72_u32 import_camera_busy(void)
{
    z72_u32 (*pressed)(z72_u32)=(z72_u32 (*)(z72_u32))0x1022cfa7u;
    if (!z72_shutter_input_active() || !z72_photo_capture_hooks_active()) return 1;
    /* Photo mode only: nothing runs in movie mode, recording or not. */
    if (*(const volatile z72_u32 *)IMPORT_SHOOTING_MODE) return 2;
    /* Standby shooting state, with no exposure or burst in progress. */
    if (!z72_photo_capture_idle() || *(const volatile z72_u32 *)IMPORT_CARD_WRITES) return 3;
    if (*(const volatile z72_u32 *)IMPORT_AF_BUSY || *(const volatile z72_u32 *)IMPORT_AF_DRIVE ||
        pressed(IMPORT_HALF_PRESS) || pressed(IMPORT_FULL_PRESS)) return 4;
    if (z72_photo_capture_owned(0)) return 5;
    /* The data store value behind eDSID_ConnectStateUsb, as the stock firmware tests it
     * when it lets a tethered camera shoot without a card. */
    if (import_usb_state()==IMPORT_USB_HOST) return 6;
    return 0;
}

/* A save outlasts the standby timer. Called at every stop test of a save, so an idle camera
 * still goes to standby. */
static inline void import_stay_awake(void)
{
    enum { REFRESH_MS=500 };
    static z72_u32 last;
    const z72_u32 now=merge_tick();
    if (now-last<REFRESH_MS) return;
    last=now;
    merge_refresh_timers();
}

#endif
