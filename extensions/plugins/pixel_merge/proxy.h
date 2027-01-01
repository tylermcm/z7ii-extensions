/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_PROXY_H
#define Z72_PIXEL_MERGE_PROXY_H

#include "z72.h"

/* The playback copy of a committed merge: an ordinary JPEG in DCIM on the same card, with
 * MERGED drawn in its pixels. The main image is 8256x5504 when memory allows. */

/* A merged file: the last committed output (output.c, valid until the next merge starts) or
 * one read back from the card (import.c). */
struct merge_metadata;
struct merge_picture {
    char path[27];
    unsigned format,width,height;
    unsigned method;                /* format, or the MERGE_DNG_ method; 0 if unknown (merged_file.c) */
    unsigned data;                  /* file offset of the first pixel; unused for JPEG */
    unsigned black[3],gain[3],orientation;
    const struct merge_metadata *metadata;  /* capture data of the first frame */
};
/* 0 when the last merge committed no file. */
const struct merge_picture *merge_picture_last(void);
/* Camera RGB in 14 bits per channel, green doubled, to sRGB in 16 bits, in place. The same
 * colour maths as the JPEG output. */
void merge_picture_render(const struct merge_picture *picture,unsigned short *samples,
                          unsigned pixels);
/* Exif of the proxy: capture data of the first frame, IFD1 thumbnail at offset 1024.
 * stamp: the camera clock, 12-byte native layout. */
void merge_picture_exif(const struct merge_picture *picture,unsigned char header[1024],
                        unsigned width,unsigned height,const unsigned char stamp[12],
                        unsigned thumbnail_bytes);

enum { PROXY_NONE, PROXY_CANCELLED, PROXY_MEMORY, PROXY_READ, PROXY_FORMAT, PROXY_WRITER,
       PROXY_IDENTIFY, PROXY_LINK, PROXY_LINKED };
struct dcf_jpeg_state;
/* Save the playback copy of a picture on its card, without a link. Returns 0 and the photo
 * in state->id, or a stage above. One caller at a time: the merge worker and the importer
 * take turns through merge_link_busy. */
unsigned merge_proxy_publish(const struct merge_picture *picture,int (*stop_requested)(void),
                             struct dcf_jpeg_state *state,void (*progress)(unsigned percent),
                             void (*parallel)(void (*run)(void *,unsigned),void *arg));

/* The marked RGB thumbnail of a picture, with black bars. */
enum { MERGE_THUMB_WIDTH=160, MERGE_THUMB_HEIGHT=120 };
int merge_proxy_thumbnail(const struct merge_picture *picture,unsigned char *rgb,int (*stop_requested)(void));

/* Merge worker only, after a successful merge. Saves the proxy and links it to the big
 * file. A failure leaves the merge as it is and no link. */
void merge_proxy_save(int (*stop_requested)(void),void (*progress)(unsigned percent),
                      void (*parallel)(void (*run)(void *,unsigned),void *arg));

struct z72_diagnostic_log;
void merge_proxy_log(struct z72_diagnostic_log *log);

#endif
