/* SPDX-License-Identifier: MIT */
#ifndef Z72_PREVIEW_CROP_H
#define Z72_PREVIEW_CROP_H
#include <stdint.h>

enum z72_preview_result {
    PREVIEW_NOT_RUN, PREVIEW_CROPPED,
    PREVIEW_CONTEXT, /* The request is not laid out as expected. */
    PREVIEW_SIZE,    /* A size that no file is cropped at. */
    PREVIEW_PLANES,  /* No preview could be checked. */
    PREVIEW_MEMORY, PREVIEW_BUSY,
    PREVIEW_AREA,    /* An image area that no file is cropped at. */
    PREVIEW_NO_TAG,  /* A photo whose RAW gets no crop tag, and no JPEG is known. */
    PREVIEW_RESULTS
};

/* Where the size of a photo came from. */
enum z72_size_source {
    SIZE_UNKNOWN,
    SIZE_OWN_JPEG,   /* This processor has encoded its JPEG. */
    SIZE_PICTURE,    /* The main picture is still described. */
    SIZE_LIKE_JPEG   /* The last JPEG on this processor with the same settings. */
};

enum { STEP_JPEG=1, STEP_RAW_PREVIEWS, STEP_JPEG_PREVIEWS, PHOTO_STEPS=8, FORMAT_WORDS=8 };

/* One call of a hook: the main JPEG of a photo, or its previews. */
struct z72_photo_step {
    uint32_t what;      /* Time taken in ms <<16, STEP_ <<12, SIZE_ <<8, PREVIEW_. */
    uint32_t time;      /* Start, in ms of this processor's own clock. */
    uint32_t context,settings; /* Their addresses. */
    uint32_t taken;     /* Hour, minute and second from the low byte up. */
    uint32_t shot;      /* Settings +0x2858. Pre-capture reads it as the exposure number. */
    uint32_t picture;   /* Address of the main picture description in the context. */
    uint32_t size;      /* Width and height of the main picture, or zero if it is not known. */
    uint32_t format[FORMAT_WORDS]; /* Settings +0x200, where the image area is. Quality and size may be near it. */
};

/* Photos taken with a teleconverter crop, and what happened to the last one.
 * For the log, except that the previews look up the size of the JPEG in step. */
struct z72_preview_status {
    uint32_t photos,cropped,result,area;
    uint32_t settings;  /* Image area, the byte that stops the RAW tag, and whether a JPEG is saved. */
    uint32_t picture;   /* Width and height of the main picture, or zero if it is not known. */
    uint32_t sizes[3];  /* Width and height of each preview that is ready. */
    uint32_t ms;        /* Time added, without the encoder. */
    uint32_t results[PREVIEW_RESULTS]; /* Photos with each result. */
    uint32_t steps;     /* Calls so far. The last ones are kept in step. */
    struct z72_photo_step step[PHOTO_STEPS];
};

/* Runs next() with the previews cropped as the files are, if they are. */
uint32_t z72_xpan_encode_previews(uint32_t request,uint32_t (*next)(uint32_t));

/* Call around the main JPEG encode. They remember its size for the previews
 * and only read the request. */
struct z72_photo_step *z72_xpan_jpeg_begin(uint32_t request,uint32_t owner,uint32_t area);
void z72_xpan_jpeg_end(struct z72_photo_step *step,uint32_t request,uint32_t area);

struct z72_preview_status *z72_xpan_slave_preview_status(void);
#endif
