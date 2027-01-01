/* SPDX-License-Identifier: MIT */
#ifndef Z72_CARD_LOAD_METRICS_H
#define Z72_CARD_LOAD_METRICS_H

#include "z72.h"

#define Z72_CARD_LOAD_METRICS_V1 0x314d4c43u

struct z72_card_file_reads {
    z72_u32 read_ms, read_calls, read_failures;
};

/* Optional suffix passed by the card entry. The measurements are complete at module entry. */
struct z72_card_load_api {
    struct z72_api base;
    z72_u32 format, chunk_bytes;
    struct z72_card_file_reads main, slave;
};

#endif
