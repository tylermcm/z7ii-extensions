/* SPDX-License-Identifier: MIT */
/* Camera services of link.c that the host test replaces. */
#ifndef MERGE_LINK_PLATFORM
#define MERGE_LINK_PLATFORM

#include "card_slots.h"
#include "native_task.h"
#include "photo_capture_state.h"
#include "pixel_merge.h"

static inline char link_ready_drive(z72_u32 card) { return z72_ready_drive(card); }
static inline int link_powering_off(void) { return z72_photo_powering_off(); }
/* The merge worker wants its turn: an import in the background gives way at once. */
static inline int link_merge_waiting(void) { return merge_get_status().state!=MERGE_IDLE; }
/* It has its turn. While it is settling, the linked deletes still finish. */
static inline int link_merge_active(void)
{
    const unsigned state=merge_get_status().state;
    return state!=MERGE_IDLE && state!=MERGE_SETTLING;
}
static inline void link_sleep(z72_u32 milliseconds) { merge_sleep(milliseconds); }

static inline int link_start_task(void (*worker)(void *))
{
    static _Alignas(4) unsigned char descriptor[28];
    static z72_u32 control[8];
    const unsigned char *original=z72_native_task_template();
    if (!original) return 0;
    /* Importing encodes photos: run below the native GUI, as the merge helper does. */
    z72_u32 low[7];
    for (z72_u32 i=0;i<sizeof(low);++i) ((unsigned char *)low)[i]=original[i];
    low[1]=30;
    return z72_native_task_start((const unsigned char *)low,descriptor,control,worker,1);
}

#endif
