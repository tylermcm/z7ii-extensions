/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "photo_capture_hooks.h"

#define WORD(a) (*(volatile z72_u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    FILE_NOTIFY_SLOT=0xb1864e0cu, FILE_NOTIFY_NATIVE=0x103cd163u,
    IMAGE_SLOT=0xb1888a9cu, IMAGE_NATIVE=0x106d2f6du,
    REVIEW_SLOT=0xb1821b34u, REVIEW_NATIVE=0x104e6ee9u
};

static int has_clients;

static void photo_notice(enum z72_photo_notice_kind kind,z72_u32 native,z72_u32 event,z72_u32 argument)
{
    z72_u32 results[Z72_FEATURE_COUNT];
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_photo_capture_events *client=z72_feature_registry[i]->photo_events;
        results[i]=client && client->notices[kind].before ? client->notices[kind].before(event,argument) : 0;
    }
    CALL(native,void,z72_u32,z72_u32)(event,argument);
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        if (results[i]) {
            const struct z72_photo_notice *notice=&z72_feature_registry[i]->photo_events->notices[kind];
            if (notice->after) notice->after(results[i]);
        }
    }
}

static void file_notice(z72_u32 event,z72_u32 argument)
{
    photo_notice(Z72_PHOTO_FILE_NOTICE,FILE_NOTIFY_NATIVE,event,argument);
}

void z72_photo_publish_image(z72_u32 event,z72_u32 argument)
{
    photo_notice(Z72_PHOTO_IMAGE_NOTICE,IMAGE_NATIVE,event,argument);
}

void z72_photo_publish_image_native(z72_u32 event,z72_u32 argument)
{
    CALL(IMAGE_NATIVE,void,z72_u32,z72_u32)(event,argument);
}

static void image_notice(z72_u32 event,z72_u32 argument)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_photo_capture_events *client=z72_feature_registry[i]->photo_events;
        if (client && client->defer_image && client->defer_image(event,argument)) return;
    }
    z72_photo_publish_image(event,argument);
}

static void review_event(z72_u32 event,z72_u32 value)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_photo_capture_events *client=z72_feature_registry[i]->photo_events;
        if (client && client->defer_review && client->defer_review(event,value)) return;
    }
    CALL(REVIEW_NATIVE,void,z72_u32,z72_u32)(event,value);
}

int z72_photo_capture_hooks_ready(void)
{
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (z72_feature_registry[i]->photo_events) has_clients=1;
    return !has_clients || (WORD(FILE_NOTIFY_SLOT)==FILE_NOTIFY_NATIVE &&
        WORD(IMAGE_SLOT)==IMAGE_NATIVE && WORD(REVIEW_SLOT)==REVIEW_NATIVE);
}

int z72_photo_capture_hooks_active(void)
{
    return WORD(FILE_NOTIFY_SLOT)==(z72_u32)file_notice &&
           WORD(IMAGE_SLOT)==(z72_u32)image_notice && WORD(REVIEW_SLOT)==(z72_u32)review_event;
}

void z72_photo_capture_hooks_install(void)
{
    if (!has_clients) return;
    __atomic_store_n(&WORD(FILE_NOTIFY_SLOT),(z72_u32)file_notice,__ATOMIC_RELEASE);
    __atomic_store_n(&WORD(IMAGE_SLOT),(z72_u32)image_notice,__ATOMIC_RELEASE);
    __atomic_store_n(&WORD(REVIEW_SLOT),(z72_u32)review_event,__ATOMIC_RELEASE);
}

int z72_photo_review_pending(void)
{
    return CALL(0x104bf36fu,z72_u32,void)()!=0;
}

int z72_photo_review_allowed(void)
{
    return !CALL(0x1063c7d5u,z72_u32,z72_u32)(0x1b15) && !CALL(0x10633afbu,z72_u32,void)();
}

int z72_photo_review_read(z72_u32 *value)
{
    if (!z72_photo_review_allowed() || !CALL(0x104bf377u,z72_u32,z72_u32 *)(value) || *value>6u) return 0;
    unsigned char display=*(volatile unsigned char *)0xb202c017u;
    if (display && display!=3 && *value) *value=2;
    return 1;
}

void z72_photo_review_ack(void)
{
    CALL(0x104bf399u,void,z72_u32)(0);
}

void z72_photo_review_replay(void)
{
    CALL(REVIEW_NATIVE,void,z72_u32,z72_u32)(6,0);
}

void z72_photo_review_show(z72_u32 value)
{
    CALL(0x10551cf3u,z72_u32,z72_u32)(value);
}
