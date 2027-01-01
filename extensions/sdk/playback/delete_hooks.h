/* SPDX-License-Identifier: MIT */
#ifndef Z72_DELETE_HOOKS_H
#define Z72_DELETE_HOOKS_H
#include "z72.h"
#include "inline_call.h"

/* Declared by a feature in struct z72_feature. Both calls run on the playback
 * task (4 KiB stack): no file access and only small stack frames. */
struct z72_delete_observer {
    /* cascade is nonzero for the deletions the user asks for in playback
     * (trash key, Delete Selected, by date, all). Returns a token for after(). */
    z72_u32 (*before)(z72_u32 id,z72_u32 mode,z72_u32 cascade);
    void (*after)(z72_u32 token,z72_u32 result); /* result 0: the stock call deleted. */
};

/* The one feature that replaces the stock delete call (burst playback). It
 * deletes through z72_stock_delete. */
typedef z72_u32 z72_delete_override(z72_u32 id,z72_u32 mode,z72_u32 cascade);
void z72_delete_set_override(z72_delete_override *override);
z72_u32 z72_stock_delete(z72_u32 id,z72_u32 mode,z72_u32 cascade);
/* Patch the stock call sites in the playback copy, once, after the clients. */
int z72_delete_hooks_prepare(void);

/* Card changes. The generation of a card counts the replacements of its
 * catalogue since boot; the handle is its mounted catalogue. */
enum z72_inline_result z72_card_watch_install(void); /* GUI task; repeat while busy. */
int z72_card_watch_ready(void);
z72_u32 z72_card_handle(z72_u32 card);
z72_u32 z72_card_generation(z72_u32 card);
#endif
