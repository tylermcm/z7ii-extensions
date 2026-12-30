/* SPDX-License-Identifier: MIT */
/* Subject AF on C 1.70. Recognition and phase selection are different
 * tasks. Keep their samples separate and only format them on manual export. */
#include "diagnostics.h"

struct meter_duration { u32 runs,total_us,max_us; };
struct meter_stages { u32 ready,scanned,count,nearby,reliable; };
enum meter_outcome {
    METER_PUBLISHED, METER_IMAGE, METER_STALE, METER_LENS, METER_EMPTY, METER_MISMATCH,
    METER_AMBIGUOUS, METER_BORDER, METER_CHANGED, METER_BUSY, METER_OUTCOMES
};
struct meter_times {
    struct meter_duration model,detail,visual,native,extra;
    u32 outcome[METER_OUTCOMES],retry,rebound,patch,matched;
    u32 paired,compared,flat;
    u32 grid_missing,grid_unreliable,grid_outside,grid_single,grid_multi;
    u32 slow,peak_setup,peak_grid,peak_pick,peak_cells;
};
static struct meter_times meter_times[2];
static struct meter_duration meter_clock_cost;

static inline u32 meter_us(void)
{
    unsigned long long stamp;
    NATIVE(0x103a30f1u,void,unsigned long long *)(&stamp);
    return (u32)stamp;
}

/* One writer per counter. Unsigned timestamp differences survive rollover.
 * Freeze a full accumulator instead of wrapping its mean to zero. */
static void meter_record(struct meter_duration *d,u32 elapsed)
{
    u32 total=LOAD(d->total_us),runs=LOAD(d->runs);
    if (elapsed>0xffffffffu-total || runs==0xffffffffu) return;
    STORE(d->total_us,total+elapsed);
    if (elapsed>LOAD(d->max_us)) STORE(d->max_us,elapsed);
    STORE(d->runs,runs+1u);
}

/* The breakdown belongs to one and the same slowest call, including any
 * scheduling pauses. A missing grid or decision leaves its interval empty. */
static void meter_phase_time(u32 focus,u32 start,u32 selected,u32 stop,
                             const struct meter_stages *stage)
{
    struct meter_times *t=&meter_times[focus-1u];
    u32 elapsed=stop-selected;
    u32 *bucket=stage->count>1 ? &t->grid_multi : stage->count ? &t->grid_single :
        !stage->nearby ? &t->grid_missing : !stage->reliable ? &t->grid_unreliable : &t->grid_outside;
    STORE(*bucket,LOAD(*bucket)+1u);
    if (elapsed>=1000u) STORE(t->slow,LOAD(t->slow)+1u);
    if (elapsed>LOAD(t->extra.max_us)) {
        STORE(t->peak_setup,stage->ready-selected);
        STORE(t->peak_grid,stage->scanned-stage->ready);
        STORE(t->peak_pick,stop-stage->scanned);
        STORE(t->peak_cells,stage->count);
    }
    meter_record(&t->native,selected-start);
    meter_record(&t->extra,elapsed);
}

static void meter_collect_time(struct z72_diagnostic_log *log)
{
#define DURATION(prefix,d) do { \
    u32 runs=LOAD((d).runs),total=LOAD((d).total_us); \
    z72_diagnostics_u32(log,prefix "_runs",runs); \
    z72_diagnostics_u32(log,prefix "_total_us",total); \
    z72_diagnostics_u32(log,prefix "_avg_us",runs ? z72_subject_af_div(total,runs) : 0); \
    z72_diagnostics_u32(log,prefix "_max_us",LOAD((d).max_us)); \
} while (0)
#define FIELD(prefix,name,v) z72_diagnostics_u32(log,prefix "_" name,LOAD(v))
#define MODE(prefix,t) do { \
    DURATION(prefix "_model",(t).model); \
    DURATION(prefix "_detail",(t).detail); \
    DURATION(prefix "_visual",(t).visual); \
    DURATION(prefix "_native",(t).native); \
    DURATION(prefix "_extra",(t).extra); \
    FIELD(prefix,"published",(t).outcome[METER_PUBLISHED]); \
    FIELD(prefix,"skip_image",(t).outcome[METER_IMAGE]); \
    FIELD(prefix,"skip_stale",(t).outcome[METER_STALE]); \
    FIELD(prefix,"skip_lens",(t).outcome[METER_LENS]); \
    FIELD(prefix,"skip_empty",(t).outcome[METER_EMPTY]); \
    FIELD(prefix,"skip_match",(t).outcome[METER_MISMATCH]); \
    FIELD(prefix,"skip_ambiguous",(t).outcome[METER_AMBIGUOUS]); \
    FIELD(prefix,"skip_border",(t).outcome[METER_BORDER]); \
    FIELD(prefix,"drop_changed",(t).outcome[METER_CHANGED]); \
    FIELD(prefix,"drop_busy",(t).outcome[METER_BUSY]); \
    FIELD(prefix,"retry_runs",(t).retry); \
    FIELD(prefix,"lens_rebound",(t).rebound); \
    FIELD(prefix,"patch_verified",(t).patch); \
    FIELD(prefix,"pair_checked",(t).compared); \
    FIELD(prefix,"pair_verified",(t).paired); \
    FIELD(prefix,"empty_flat",(t).flat); \
    FIELD(prefix,"grid_missing",(t).grid_missing); \
    FIELD(prefix,"grid_unreliable",(t).grid_unreliable); \
    FIELD(prefix,"grid_outside",(t).grid_outside); \
    FIELD(prefix,"grid_single",(t).grid_single); \
    FIELD(prefix,"grid_multi",(t).grid_multi); \
    FIELD(prefix,"feedback_matches",(t).matched); \
    FIELD(prefix,"extra_ge_1ms",(t).slow); \
    FIELD(prefix,"peak_setup_us",(t).peak_setup); \
    FIELD(prefix,"peak_grid_us",(t).peak_grid); \
    FIELD(prefix,"peak_pick_us",(t).peak_pick); \
    FIELD(prefix,"peak_cells",(t).peak_cells); \
} while (0)
    FIELD("bird_afc","locked",afc_bird.locked);
    FIELD("bird_afc","repeated",afc_bird.repeated);
    FIELD("bird_afc","yielded",afc_bird.yielded);
    FIELD("bird_afc","advanced",afc_bird.advanced);
    FIELD("aircraft_afc","locked",afc_aircraft.locked);
    FIELD("aircraft_afc","repeated",afc_aircraft.repeated);
    FIELD("aircraft_afc","yielded",afc_aircraft.yielded);
    FIELD("aircraft_afc","advanced",afc_aircraft.advanced);
    DURATION("clock",meter_clock_cost);
    MODE("afs",meter_times[0]);
    MODE("afc",meter_times[1]);
#undef MODE
#undef FIELD
#undef DURATION
}

const struct z72_diagnostics_source z72_subject_af_meter_diagnostics={"subject_af_timing",meter_collect_time};
