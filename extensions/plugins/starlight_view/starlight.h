/* SPDX-License-Identifier: MIT */
#ifndef Z72_STARLIGHT_H
#define Z72_STARLIGHT_H

struct z72_diagnostic_log;

int starlight_enabled(void);
int starlight_available(void);
void starlight_activation_refused(void);
void starlight_update(void);
void starlight_diagnostics(struct z72_diagnostic_log *log);

#endif
