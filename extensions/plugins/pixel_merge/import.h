/* SPDX-License-Identifier: MIT */
#ifndef Z72_PIXEL_MERGE_IMPORT_H
#define Z72_PIXEL_MERGE_IMPORT_H

/* Merged files already in Synthesis without a photo get one, with its link, while the
 * camera is idle: after power-up, a card change and linked deletes. */
#include "z72.h"

struct z72_diagnostic_log;

/* Link worker, a few times a second. Imports at most one file per call. */
int merge_auto_import_enabled(void);
int merge_auto_import_save(z72_u32 enabled);
/* Complete only the merge that owns the current job, never a directory scan. */
void merge_import_current(const char *path,int (*stop_requested)(void));
void merge_import_step(void);
/* Shutter input task: a save in progress is abandoned. */
void merge_import_touch(z72_u32 event);
/* Merge worker, while no import runs: the file of this name is new, or has a photo that
 * could not be linked. */
void merge_import_forget(const char *path);
void merge_import_skip(const char *path);
/* Merge worker, after a new link: look at the cards again. */
void merge_import_wake(void);
/* The link worker has seen the cards in their slots: merge_import_all may run. */
int merge_import_ready(void);
/* Merge worker, asked from the menu: the same for every such file at once, without waiting for
 * an idle camera. report: the number of the file, the files in all, percent of this file. */
struct merge_import_total { unsigned shown,failed,total,stopped; };
struct merge_import_total merge_import_all(int (*stop_requested)(void),
    void (*report)(unsigned number,unsigned total,unsigned percent),
    void (*parallel)(void (*run)(void *,unsigned),void *arg));
void merge_import_collect(struct z72_diagnostic_log *log);

#endif
