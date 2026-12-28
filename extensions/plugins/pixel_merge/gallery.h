/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_GALLERY_H
#define Z72_PIXEL_MERGE_GALLERY_H

#include "dcim_catalog.h"
#include "photo_grid_layout.h"
#include "pixel_grid.h"
#include "work_buffer.h"

enum {
    MERGE_GALLERY_TILES=Z72_PHOTO_GRID_TILES, MERGE_THUMB_W=160, MERGE_THUMB_H=120,
    MERGE_THUMB_RGB_BYTES=MERGE_THUMB_W*MERGE_THUMB_H*3
};

struct merge_group {
    z72_u32 ids[PIXEL_MAX_SHOTS];
    unsigned count,packed,thumbnail;
    char label[20];
};

struct merge_gallery_cursor {
    struct dcim_folder folder;
    z72_u32 id;
};

/* The menu owns navigation. The merge worker publishes the scanned page. */
struct merge_gallery {
    struct merge_gallery_cursor next;
    struct z72_buffer history[2];
    unsigned active,capacity,page,last_page,count;
    struct merge_group groups[MERGE_GALLERY_TILES];
    unsigned char (*pixels)[MERGE_THUMB_W*MERGE_THUMB_H*4];
    struct z72_buffer thumbnails;
};

void merge_gallery_reset(struct merge_gallery *gallery);
int merge_gallery_step(struct merge_gallery *gallery,int step);
void merge_gallery_scan(struct merge_gallery *gallery,int (*stop_requested)(void));

#endif
