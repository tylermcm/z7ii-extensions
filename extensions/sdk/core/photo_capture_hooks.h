/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_CAPTURE_HOOKS_H
#define Z72_PHOTO_CAPTURE_HOOKS_H

#include "z72.h"

enum z72_photo_notice_kind { Z72_PHOTO_FILE_NOTICE, Z72_PHOTO_IMAGE_NOTICE, Z72_PHOTO_NOTICE_COUNT };

struct z72_photo_notice {
    /* Inspect a borrowed payload before the stock callback. A nonzero result
     * is a scalar token to publish after the stock callback returns. */
    z72_u32 (*before)(z72_u32 event,z72_u32 argument);
    void (*after)(z72_u32 result);
};

struct z72_photo_capture_events {
    struct z72_photo_notice notices[Z72_PHOTO_NOTICE_COUNT];
    int (*defer_image)(z72_u32 event,z72_u32 argument);
    int (*defer_review)(z72_u32 event,z72_u32 value);
};

int z72_photo_capture_hooks_ready(void);
int z72_photo_capture_hooks_active(void);
void z72_photo_capture_hooks_install(void);

/* Publish an owned copy of a deferred image through the normal observers. */
void z72_photo_publish_image(z72_u32 event,z72_u32 argument);
/* The same without observers: the photo is catalogued, and nothing else reacts to it. */
void z72_photo_publish_image_native(z72_u32 event,z72_u32 argument);
int z72_photo_review_pending(void);
int z72_photo_review_allowed(void);
int z72_photo_review_read(z72_u32 *value);
void z72_photo_review_ack(void);
void z72_photo_review_replay(void);
void z72_photo_review_show(z72_u32 value);

#endif
