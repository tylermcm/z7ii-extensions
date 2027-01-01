/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_ADOPT_H
#define Z72_PIXEL_MERGE_ADOPT_H

/* A merged file becomes a photo of its own, in the place and with the number of its playback
 * copy (a JPEG in DCIM), and the copy goes away. A DNG, TIF or NEFX carries that copy from then
 * on as embedded previews. A JPEG takes over its header and previews. Needs the dng_playback
 * feature. */
#include "z72.h"

struct merge_picture;
struct merge_metadata;
enum { MERGE_PROXY_EXIF=152, MERGE_PROXY_INTEROP=496, MERGE_PROXY_NOTE=926 };
struct z72_diagnostic_log;

enum { ADOPT_DONE, ADOPT_LATER, ADOPT_RETRY, ADOPT_SKIP, ADOPT_KEEP };   /* KEEP: this one stays with its copy */

/* The camera accepts these files in DCIM. */
int merge_adopt_ready(void);
/* Names a JPEG, whose Exif merge_picture_exif wrote, for the file information of playback. */
void merge_jpeg_quality(unsigned char *tiff,const struct merge_metadata *metadata);
/* Link worker or exclusive merge job, for a merged file in Synthesis with a linked photo. parse: read the merged file
 * back, 0 if it is not one. Every step leaves the complete merge and a photo that shows it, and
 * a later call continues after an interruption. */
unsigned merge_adopt(const char *path,const struct merge_picture *(*parse)(const char *path),
                     int (*stop_requested)(void));

#endif
