/* SPDX-License-Identifier: MIT */
#ifndef Z72_USB_PTP_H
#define Z72_USB_PTP_H

#include "z72.h"

/* First seven words are the native C 1.70 operation descriptor. */
struct z72_ptp_operation {
    z72_u32 opcode,phase,context,before;
    int (*prepare)(z72_u32,const z72_u32 *);
    int (*execute)(z72_u32,const z72_u32 *);
    z72_u32 init;
    int (*active)(void);
    void (*disconnect)(void);
};

enum { Z72_PTP_AF, Z72_PTP_LOG, Z72_PTP_CLIENTS };
int z72_ptp_register(z72_u32 slot,const struct z72_ptp_operation *operation);
#endif
