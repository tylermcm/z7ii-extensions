/* SPDX-License-Identifier: MIT */
#ifndef Z72_DCF_JPEG_H
#define Z72_DCF_JPEG_H

#include "z72.h"

/* One ordinary JPEG in DCIM, with a DCF thumbnail and MPF previews, registered through the
 * native photo file lifecycle. One save at a time; main CPU task context. */
enum { DCF_JPEG_HEADER=1024, DCF_JPEG_CHUNK=65536, DCF_JPEG_CONTEXT=0x2870,
       DCF_JPEG_THUMB_WIDTH=160, DCF_JPEG_THUMB_HEIGHT=120,
       DCF_JPEG_PREVIEW_WIDTH=1620, DCF_JPEG_PREVIEW_HEIGHT=1080 };
enum dcf_jpeg_stage { DCF_JPEG_NONE, DCF_JPEG_GUARD, DCF_JPEG_DATE, DCF_JPEG_WORKSPACE, DCF_JPEG_ENCODE,
    DCF_JPEG_RESERVE, DCF_JPEG_ID, DCF_JPEG_OBJECT, DCF_JPEG_DESTINATION, DCF_JPEG_OPEN, DCF_JPEG_WRITE,
    DCF_JPEG_FINALIZE, DCF_JPEG_METADATA, DCF_JPEG_READY };

/* A DCF_JPEG_ENCODE failure has status 1 when the banded main image passed main_limit.
 * notice: the native image notice of a saved file, when noticed is nonzero. The caller
 * publishes it after dcf_jpeg_save returns, to the catalogue only or also to observers. */
struct dcf_jpeg_state { z72_u32 stage,status,id,noticed,notice[5]; };
enum { DCF_JPEG_EVENT=0x041f0002u };

/* Optional: the main image is produced in bands while it is encoded, instead of being scaled
 * from pixels. Its width and height are multiples of 16 and 8, and no band shows black bars. */
struct dcf_jpeg;
struct dcf_jpeg_bands {
    z72_u32 rows;                   /* rows per load, a multiple of 8, at most 128 */
    /* Make rows [y,y+rows) available to fill. 0 ends the save. Called in order. */
    int (*load)(const struct dcf_jpeg *job,z72_u32 y,z72_u32 rows);
    /* Write columns [x,x+columns) of the rows [y,y+8) into the RGB rows at rgb, whose first
     * row is y. x and columns are multiples of 16. Lanes 0 and 1 may run at once. */
    void (*fill)(const struct dcf_jpeg *job,unsigned char *rgb,z72_u32 stride,z72_u32 y,
                 z72_u32 x,z72_u32 columns,unsigned lane);
    /* Optional: call run(arg,0) and run(arg,1), at the same time when a second core is free. */
    void (*parallel)(void (*run)(void *,unsigned),void *arg);
    /* After the last band, before pixels are read for the previews. */
    void (*done)(const struct dcf_jpeg *job);
};

struct dcf_jpeg {
    const unsigned char *pixels;    /* R, G, B first in each pixel of `step` bytes */
    z72_u32 width,height,step;
    z72_u32 main_width,main_height;
    z72_u32 main_limit,preview_limit;       /* encoded bytes */
    char drive;
    /* opening: also check everything that must hold before a file is created. */
    int (*allowed)(const struct dcf_jpeg *job,int opening);
    /* Fills the DCF_JPEG_HEADER bytes of Exif. date: current clock, native 12-byte layout.
     * thumbnail_bytes is 0 while the previews are encoded. */
    void (*exif)(const struct dcf_jpeg *job,unsigned char *header,z72_u32 width,z72_u32 height,
                 const unsigned char date[12],z72_u32 thumbnail_bytes);
    /* Optional: draw over eight rows of RGB of any of the encoded images, from row y. */
    void (*mark)(const struct dcf_jpeg *job,unsigned char *rows,z72_u32 stride,z72_u32 y,
                 z72_u32 width,z72_u32 height);
    const void *(*stage)(const void *data,z72_u32 bytes);  /* DCF_JPEG_CHUNK card transfer copy */
    unsigned char *context;         /* DCF_JPEG_CONTEXT bytes */
    const struct dcf_jpeg_bands *bands;
    int coarse;                     /* banded main image: quantizers doubled */
    const void *arg;
    struct dcf_jpeg_state *state;
};

int dcf_jpeg_save(const struct dcf_jpeg *job);
/* Another caller waits for the encoder: a background save should stop. */
int dcf_jpeg_wanted(void);
/* photo_events.defer_image of every feature that saves through dcf_jpeg_save. */
int dcf_jpeg_defer_image(z72_u32 event,z72_u32 argument);

#endif
