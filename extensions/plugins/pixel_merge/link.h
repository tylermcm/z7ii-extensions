/* SPDX-License-Identifier: MIT */
#ifndef Z72_MERGE_LINK_H
#define Z72_MERGE_LINK_H

/* Links from the DCIM copy of a merged picture to the merged file in
 * Synthesis. Deleting the copy with a stock delete deletes the linked file.
 * Any doubt or mismatch keeps the file. */
#include "z72.h"

struct z72_diagnostic_log;

enum { MERGE_LINK_PATH_SIZE=sizeof("B:\\Synthesis\\PS000000.NEFX") };

/* path: "X:\Synthesis\PSnnnnnn.EXT". hash: size and fixed 64 KiB blocks. */
struct merge_big_file { char path[MERGE_LINK_PATH_SIZE]; unsigned size,high,hash; };

/* Purge and persist every link naming this path. Call once the final name is
 * chosen, before the commit rename. Returns 0 if the index was not written. */
int merge_link_forget(const char *path);
/* The same for one link, whose photo adopt.c has replaced. */
int merge_link_drop(const char *path,z72_u32 proxy_id);
/* Reads the card: worker tasks only. Returns 1 and fills file, or 0. */
int merge_big_file_identify(const char *path,struct merge_big_file *file);
/* The file still starts with the bytes that were identified. Only a tail that adopt.c was
 * appending may follow them. */
int merge_big_file_same(const struct merge_big_file *file);
enum { MERGE_ROOT_DIRECTORY=8,          /* the TIFF directory of every merged file as written */
       MERGE_TAIL_ALIGN=512, MERGE_TAIL_DIRECTORY=2048,
       MERGE_TAIL_SAVED=MERGE_TAIL_DIRECTORY-16 };  /* there: the header bytes under the view */
static inline unsigned merge_tail_base(unsigned size)
{
    return (size+MERGE_TAIL_ALIGN-1)&~(MERGE_TAIL_ALIGN-1u);
}
/* A directory at root was written by adopt.c after a merge of this size. */
static inline int merge_tail_root(unsigned root,unsigned size)
{
    const unsigned base=merge_tail_base(size);
    return root>=base && root<base+MERGE_TAIL_DIRECTORY;
}
/* Link the published copy to file and persist. 0: no link was made. */
int merge_link_add(z72_u32 proxy_id,const struct merge_big_file *file);
/* A linked delete is running. A merge waits for it before writing. */
int merge_link_busy(void);
/* Watch the cards and start the link worker, once. Startup and GUI task. */
void merge_link_start(void);
void merge_link_collect(struct z72_diagnostic_log *log);

/* For the importer (import.c), which runs on the link worker. */
int merge_link_import_ready(void);      /* the index is loaded and card changes are seen */
int merge_link_import_blocked(void);    /* a linked delete or an index write is pending */
z72_u32 merge_link_delete_count(void);  /* stock deletes seen: any change stops a save */
z72_u32 merge_link_finished(void);      /* linked deletes done */
void merge_link_hold(int held);         /* a merge waits while this is held */
/* 1: a link names this file and its photo exists. 0: no link names it. -1: the catalogue
 * cannot tell. -2: linked, but no photo of those links is on this card. */
int merge_link_present(const char *path);
/* The unprotected, unchanged photo of the only such link that names this file. */
int merge_link_photo(const char *path,z72_u32 *proxy,struct merge_big_file *file);
int merge_link_make_room(void);         /* a full table drops links whose files are all gone */
int merge_link_probe(void);             /* write the index now. 1: written */
/* As merge_link_add, but never drops another link to make room. A link that could not be
 * written stays in memory and is written later. 0: no link was made. */
int merge_link_add_new(z72_u32 proxy_id,const struct merge_big_file *file);

#endif
