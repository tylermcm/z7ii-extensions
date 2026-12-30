/* SPDX-License-Identifier: MIT */
#ifndef Z72_DEV_RESTART_H
#define Z72_DEV_RESTART_H

enum { Z72_DEV_RESTART_CHECK=7, Z72_DEV_RESTART };
int z72_restart_pending(void);
int z72_restart_ready(void);
void z72_restart_request(void);

#endif
