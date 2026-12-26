/* SPDX-License-Identifier: MIT */
#ifndef Z72_PREVIEW_CROP_H
#define Z72_PREVIEW_CROP_H
#include <stdint.h>

enum z72_preview_result {
    PREVIEW_NOT_RUN, PREVIEW_CROPPED,
    PREVIEW_CONTEXT, /* The request is not laid out as expected. */
    PREVIEW_SIZE,    /* An image area or size that no file is cropped at. */
    PREVIEW_PLANES,  /* No preview could be checked. */
    PREVIEW_MEMORY, PREVIEW_BUSY
};

/* Photos taken with a teleconverter crop, and what happened to the last one.
 * For the log only. */
struct z72_preview_status {
    uint32_t photos,cropped,result,area;
    uint32_t settings;  /* Image area, the byte that stops the RAW tag, and whether a JPEG is saved. */
    uint32_t picture;   /* Width and height of the main picture, or zero if it is not known. */
    uint32_t sizes[3];  /* Width and height of each preview that is ready. */
    uint32_t ms;        /* Time added, without the encoder. */
};

/* Runs next() with the previews cropped as the files are, if they are. */
uint32_t z72_xpan_encode_previews(uint32_t request,uint32_t (*next)(uint32_t));

struct z72_preview_status *z72_xpan_slave_preview_status(void);
#endif
