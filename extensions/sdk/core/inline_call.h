/* SPDX-License-Identifier: MIT */
#ifndef Z72_INLINE_CALL_H
#define Z72_INLINE_CALL_H

#include "z72.h"

/* Four Thumb instruction bytes and an eight-byte caller-owned branch island in the
 * C 1.70 main engine's relocated code. The next four bytes are checked too. */
struct z72_inline_site {
    z72_u32 site, original, continuation, island;
};

enum z72_inline_result { Z72_INLINE_BUSY, Z72_INLINE_READY, Z72_INLINE_MISMATCH };

/* The call form replaces a Thumb BL. The entry form redirects PUSH.W,
 * PUSH followed by register MOV, or unconditional B.W, preserving LR.
 * Its owner replays the original instructions. */
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *site,z72_u32 target);
enum z72_inline_result z72_inline_call_restore(const struct z72_inline_site *site,z72_u32 target);
/* For a caller that has just compared the code around the call with a known
 * hash. The four bytes after the call are not checked again. */
enum z72_inline_result z72_inline_call_install_verified(const struct z72_inline_site *site,z72_u32 target);
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *site,z72_u32 target);
enum z72_inline_result z72_inline_entry_restore(const struct z72_inline_site *site,z72_u32 target);
/* Whole-function replacement. The caller verifies the instruction window and
 * supplies any native fallback, including instructions spanning that window. */
enum z72_inline_result z72_inline_replace_install(const struct z72_inline_site *site,z72_u32 target);
enum z72_inline_result z72_inline_replace_restore(const struct z72_inline_site *site,z72_u32 target);

/* F2 owns the property callback. Other callers can validate the shared entry. */
enum z72_inline_result z72_property_reader_hook_install(z72_u32 target);
int z72_property_reader_ready(void);

#endif
