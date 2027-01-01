/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_MERGED_FILE_H
#define Z72_PIXEL_MERGE_MERGED_FILE_H

/* Read back what the playback copy needs from a merged file that is already on the card:
 * only the layouts the writers of this module have produced. Every offset and count is
 * checked against the file. No card calls here: the caller supplies the reads. */
#include "z72.h"

struct merge_picture;
struct merge_metadata;

enum { MERGED_SCRATCH_BYTES=2048 };
/* In the Exif block of a merged JPEG that became a photo (adopt.c): no copy and no other JPEG
 * of the camera has it. */
enum { MERGED_PHOTO_MARK=1008, MERGED_PHOTO_BYTES=16 };
static const char merged_photo_mark[MERGED_PHOTO_BYTES+1]="Z72 MERGED PHOTO";
struct merged_file {
    /* Exactly `bytes` at `offset` into data (64-byte aligned, at most MERGED_SCRATCH_BYTES,
     * rounded up to 64 for the card service). Returns 0 on a read error. */
    int (*read)(void *context,z72_u32 offset,unsigned char *data,z72_u32 bytes);
    void *context;
    z72_u32 size;
};
struct merged_scratch {
    _Alignas(64) unsigned char ifd[MERGED_SCRATCH_BYTES];
    _Alignas(64) unsigned char value[MERGED_SCRATCH_BYTES];
};

/* path selects the layout by its extension. Fills picture (format, width, height, data,
 * black, gain, orientation; not the path) and metadata. Returns 1, 0 for a file that is
 * not a complete merge, or -1 for a read error. */
int merged_file_parse(const struct merged_file *file,const char *path,struct merge_picture *picture,
                      struct merge_metadata *metadata,struct merged_scratch *scratch);

#endif
