/* SPDX-License-Identifier: MIT */
#ifndef Z72_EXTENSION_DIAGNOSTICS_H
#define Z72_EXTENSION_DIAGNOSTICS_H

#include "z72.h"

struct z72_diagnostic_log;

/* Used by menu export and USB diagnostics. Report a bounded snapshot of feature
 * state without changing it or accessing the card. Section names, keys and
 * text values are single-line ASCII. */
struct z72_diagnostics_source {
    const char *section;
    void (*collect)(struct z72_diagnostic_log *log);
};

void z72_diagnostics_text(struct z72_diagnostic_log *log,const char *key,const char *value);
void z72_diagnostics_u32(struct z72_diagnostic_log *log,const char *key,z72_u32 value);
struct z72_card_load_api;
const struct z72_card_load_api *z72_card_load_stats(void);
void z72_card_load_collect(struct z72_diagnostic_log *log);

#endif
