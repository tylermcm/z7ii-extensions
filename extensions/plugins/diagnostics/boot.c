/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"
#include "card_load_metrics.h"
#include "host_load_diagnostics.h"
#include "host_version.h"

typedef z72_u32 u32;

void z72_card_load_collect(struct z72_diagnostic_log *log)
{
    const struct z72_card_load_api *stats=z72_card_load_stats();
    z72_diagnostics_u32(log,"available",stats!=0);
    if (!stats) return;
    z72_diagnostics_u32(log,"chunk_bytes",stats->chunk_bytes);
    z72_diagnostics_u32(log,"main_read_ms",stats->main.read_ms);
    z72_diagnostics_u32(log,"main_read_calls",stats->main.read_calls);
    z72_diagnostics_u32(log,"main_read_failures",stats->main.read_failures);
    z72_diagnostics_u32(log,"slave_read_ms",stats->slave.read_ms);
    z72_diagnostics_u32(log,"slave_read_calls",stats->slave.read_calls);
    z72_diagnostics_u32(log,"slave_read_failures",stats->slave.read_failures);
}

enum { R4_DIAGNOSTICS_OFFSET=48, R4_LOADED=11 };
_Static_assert(sizeof(struct load_diagnostics)==144,"R4 diagnostics v1 layout");

static const volatile struct load_diagnostics *boot_record(void)
{
    enum z72_host_revision host=z72_host_detect();
    if (host!=Z72_HOST_R4 && host!=Z72_HOST_R4_DEV && host!=Z72_HOST_R5) return 0;
    const volatile u32 *anchor=(const volatile u32 *)0xb18aedb8u;
    u32 state=anchor[0];
    if (state<0xb0000000u || state>0xc0000000u-R4_DIAGNOSTICS_OFFSET-sizeof(struct load_diagnostics)-sizeof(struct z72_startup_timing) ||
        (state&3u) || (state^anchor[1])!=~0u) return 0;
    const volatile struct load_diagnostics *d=(const volatile void *)(state+R4_DIAGNOSTICS_OFFSET);
    if (d->version!=1u || d->size!=sizeof(*d) ||
        __atomic_load_n(&d->status,__ATOMIC_ACQUIRE)!=R4_LOADED ||
        d->slot>Z72_LOAD_SLOT_SD || !d->attempts || d->module_result) return 0;
    return d;
}

static void boot_collect(struct z72_diagnostic_log *log)
{
    const volatile struct load_diagnostics *d=boot_record();
    z72_diagnostics_u32(log,"available",d!=0);
    if (!d) return;
#define FIELD(name) z72_diagnostics_u32(log,#name,d->name)
    z72_diagnostics_text(log,"bin_slot",d->slot==Z72_LOAD_SLOT_SD ? "SD (B:)" : "CFB (A:)");
    FIELD(started_ms);
    FIELD(elapsed_ms);
    FIELD(app_wait_ms);
    FIELD(card_wait_ms);
    FIELD(open_ms);
    FIELD(read_ms);
    FIELD(close_ms);
    FIELD(allocate_ms);
    FIELD(image_ms);
    FIELD(crc_ms);
    FIELD(reloc_ms);
    FIELD(bss_ms);
    FIELD(cache_ms);
    FIELD(entry_ms);
    FIELD(file_bytes);
    FIELD(polls);
    FIELD(attempts);
    FIELD(read_calls);
    FIELD(read_retries);
    FIELD(open_failures);
    FIELD(read_failures);
    FIELD(close_failures);
#undef FIELD
    if (z72_host_detect()==Z72_HOST_R5 && z72_is_host_r51()) {
        const volatile struct z72_startup_timing *t=(const volatile void *)(d+1);
#define TIMING(name) z72_diagnostics_u32(log,#name,t->name)
        TIMING(first_ready_ms);
        TIMING(first_open_ms);
        TIMING(first_open_error);
        TIMING(last_open_error);
        TIMING(prepared_ms);
        TIMING(entry_start_ms);
#undef TIMING
    }
}

const struct z72_diagnostics_source z72_boot_diagnostics={"r4_startup",boot_collect};
