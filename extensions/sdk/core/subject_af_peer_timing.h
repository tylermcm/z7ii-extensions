/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"

struct af_duration { u32 runs,total_us,max_us; };
struct af_perf { u32 revision,local_hits,peer_hits,peer_timeouts,peer_cancelled,slave_timing_missing,slave_timing_reports;
                 struct af_duration local,slave,peer; };
struct af_peer_sample { u32 roundtrip_us,slave_ticks,slave_report; };
static struct af_perf aircraft_perf,vehicle_perf;

#define PERF_LOAD(value) __atomic_load_n(&(value),__ATOMIC_RELAXED)
#define PERF_STORE(value,data) __atomic_store_n(&(value),(data),__ATOMIC_RELAXED)
#define PERF_INC(value) PERF_STORE(value,PERF_LOAD(value)+1u)

static u32 af_perf_us(void)
{
    unsigned long long stamp;
    CALL(0x103a30f1u,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

static void af_record_duration(struct af_duration *duration,u32 elapsed)
{
    u32 total=PERF_LOAD(duration->total_us),runs=PERF_LOAD(duration->runs);
    if (elapsed>0xffffffffu-total || runs==0xffffffffu) return;
    PERF_STORE(duration->total_us,total+elapsed);
    PERF_STORE(duration->runs,runs+1u);
    if (elapsed>PERF_LOAD(duration->max_us)) PERF_STORE(duration->max_us,elapsed);
}

/* Only the subject worker writes. Export takes a bounded, coherent snapshot. */
static void af_record_perf(struct af_perf *stats,enum peer_result result,u32 local_us,
                           const struct af_peer_sample *sample,int found)
{
    __atomic_add_fetch(&stats->revision,1u,__ATOMIC_ACQ_REL);
    switch (result) {
    case PEER_LOCAL:
        af_record_duration(&stats->local,local_us);
        if (found) PERF_INC(stats->local_hits);
        break;
    case PEER_HIT:
    case PEER_MISS:
        af_record_duration(&stats->peer,sample->roundtrip_us);
        if (found) PERF_INC(stats->peer_hits);
        if (sample->slave_report) PERF_INC(stats->slave_timing_reports);
        if (sample->slave_ticks)
            af_record_duration(&stats->slave,sample->slave_ticks/Z72_SUBJECT_AF_COUNTER_MHZ);
        else
            PERF_INC(stats->slave_timing_missing);
        break;
    case PEER_TIMEOUT: PERF_INC(stats->peer_timeouts); break;
    case PEER_CANCELLED: PERF_INC(stats->peer_cancelled); break;
    }
    __atomic_add_fetch(&stats->revision,1u,__ATOMIC_RELEASE);
}

static void af_collect_perf(struct z72_diagnostic_log *log,const struct af_perf *stats)
{
    struct af_perf snapshot;
    int valid=0;
    for (unsigned i=0;i<3u && !valid;++i) {
        u32 revision=__atomic_load_n(&stats->revision,__ATOMIC_ACQUIRE);
        if (revision&1u) continue;
#define COPY(field) snapshot.field=PERF_LOAD(stats->field)
#define SAMPLE(name) COPY(name.runs); COPY(name.total_us); COPY(name.max_us)
        COPY(local_hits);
        COPY(peer_hits);
        COPY(peer_timeouts);
        COPY(peer_cancelled);
        COPY(slave_timing_missing);
        COPY(slave_timing_reports);
        SAMPLE(local);
        SAMPLE(slave);
        SAMPLE(peer);
#undef SAMPLE
#undef COPY
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        valid=revision==PERF_LOAD(stats->revision);
    }
    z72_diagnostics_text(log,"snapshot",valid ? "ok" : "busy");
    if (!valid) return;
#define REPORT(prefix,s) do { \
    z72_diagnostics_u32(log,prefix "_runs",(s).runs); \
    z72_diagnostics_u32(log,prefix "_total_us",(s).total_us); \
    z72_diagnostics_u32(log,prefix "_avg_us",(s).runs ? z72_subject_af_div((s).total_us,(s).runs) : 0); \
    z72_diagnostics_u32(log,prefix "_max_us",(s).max_us); \
} while (0)
    REPORT("local",snapshot.local);
    REPORT("slave",snapshot.slave);
    REPORT("peer",snapshot.peer);
#undef REPORT
    z72_diagnostics_u32(log,"local_hits",snapshot.local_hits);
    z72_diagnostics_u32(log,"peer_hits",snapshot.peer_hits);
    z72_diagnostics_u32(log,"peer_timeouts",snapshot.peer_timeouts);
    z72_diagnostics_u32(log,"peer_cancelled",snapshot.peer_cancelled);
    z72_diagnostics_u32(log,"slave_timing_missing",snapshot.slave_timing_missing);
    z72_diagnostics_u32(log,"slave_timing_reports",snapshot.slave_timing_reports);
}

static void aircraft_timing_collect(struct z72_diagnostic_log *log) { af_collect_perf(log,&aircraft_perf); }
static void vehicle_timing_collect(struct z72_diagnostic_log *log) { af_collect_perf(log,&vehicle_perf); }
const struct z72_diagnostics_source z72_aircraft_timing={"aircraft_af_perf",aircraft_timing_collect};
const struct z72_diagnostics_source z72_vehicle_timing={"vehicle_af_perf",vehicle_timing_collect};

#undef PERF_INC
#undef PERF_STORE
#undef PERF_LOAD
