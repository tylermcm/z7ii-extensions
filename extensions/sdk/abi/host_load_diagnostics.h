/* SPDX-License-Identifier: MIT */
#ifndef Z72_HOST_LOAD_DIAGNOSTICS_H
#define Z72_HOST_LOAD_DIAGNOSTICS_H

#include <stdint.h>

/* Native-endian words read through the host anchor after extension_result. */
struct load_diagnostics {
    uint32_t version, size, started_ms, elapsed_ms, app_wait_ms, card_wait_ms;
    uint32_t polls, slot, attempts, read_retries, file_bytes, requested_bytes, actual_bytes;
    uint32_t read_calls, read_failures, max_request_bytes, open_failures, close_failures;
    uint32_t open_rc, read_rc, close_rc, failed_read_rc, failed_read_actual;
    uint32_t open_ms, read_ms, close_ms, allocate_ms, image_ms, crc_ms, bss_ms;
    uint32_t reloc_ms, cache_ms, entry_ms, module_result, retained_failed_image, status;
};

/* R5.1 appends this block after v1 without changing existing field offsets.
 * Timestamps are relative to the host worker, including time before UI readiness. */
struct z72_startup_timing {
    uint32_t first_ready_ms, first_open_ms, first_open_error, last_open_error;
    uint32_t prepared_ms, entry_start_ms;
};

#endif
