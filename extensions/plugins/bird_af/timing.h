/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_TIMING_H
#define Z72_BIRD_TIMING_H

#include "diagnostics.h"

struct bird_duration { u32 runs,total_ms,max_ms; };
static struct bird_duration eye_time,joint_time,local_time,peer_time,frame_time;
static u32 eye_applied,joint_hits,peer_timeouts;

struct bird_work_totals { u32 runs,rows,assisted,dual; };
static struct bird_work_totals peer_work;

static void bird_record_work(struct bird_work_totals *stats,const struct z72_subject_af_work *work)
{
    if (work->tag!=Z72_BIRD_WORK_TAG || work->assisted>work->rows) return;
    STORE(stats->runs,LOAD(stats->runs)+1u);
    STORE(stats->rows,LOAD(stats->rows)+work->rows);
    STORE(stats->assisted,LOAD(stats->assisted)+work->assisted);
    if (work->core_mask==3u && work->assisted && work->assisted<work->rows)
        STORE(stats->dual,LOAD(stats->dual)+1u);
}

/* Only the subject worker writes. The menu reads bounded counters at export. */
static void bird_record_duration(struct bird_duration *duration,u32 ms)
{
    STORE(duration->total_ms,LOAD(duration->total_ms)+ms);
    if (ms>LOAD(duration->max_ms)) STORE(duration->max_ms,ms);
    STORE(duration->runs,LOAD(duration->runs)+1u);
}

static void bird_record_eye(u32 ms,int applied)
{
    if (applied) STORE(eye_applied,LOAD(eye_applied)+1u);
    bird_record_duration(&eye_time,ms);
}

static void bird_record_detection(u32 detect_ms,u32 elapsed_ms,int local,int timeout,int found)
{
    if (!found) bird_eye_reset();
    if (!local && !timeout) bird_record_work(&peer_work,z72_subject_af_bird_work());
    if (timeout) {
        STORE(peer_timeouts,LOAD(peer_timeouts)+1u);
        return;
    }
    if (found) STORE(joint_hits,LOAD(joint_hits)+1u);
    bird_record_duration(local ? &local_time : &peer_time,detect_ms);
    bird_record_duration(&joint_time,detect_ms);
    bird_record_duration(&frame_time,elapsed_ms);
}

static void bird_collect_timing(struct z72_diagnostic_log *log)
{
    z72_diagnostics_text(log,"model","bird_s4_perch");
    z72_diagnostics_u32(log,"eye_submitted",LOAD(bird_eye_output.submitted));
    z72_diagnostics_u32(log,"eye_no_stage",LOAD(bird_eye_output.no_stage));
    z72_diagnostics_u32(log,"slave_reports",LOAD(peer_work.runs));
    z72_diagnostics_u32(log,"slave_dual_runs",LOAD(peer_work.dual));
    z72_diagnostics_u32(log,"slave_rows",LOAD(peer_work.rows));
    z72_diagnostics_u32(log,"slave_assist_rows",LOAD(peer_work.assisted));
    z72_diagnostics_u32(log,"applied",LOAD(eye_applied));
    z72_diagnostics_u32(log,"accept_direct",LOAD(eye_gate.direct));
    z72_diagnostics_u32(log,"accept_confirmed",LOAD(eye_gate.confirmed));
    z72_diagnostics_u32(log,"reject_roi",LOAD(eye_gate.roi));
    z72_diagnostics_u32(log,"reject_move",LOAD(eye_gate.move));
    z72_diagnostics_u32(log,"reject_score",LOAD(eye_gate.score));
    z72_diagnostics_u32(log,"reject_first",LOAD(eye_gate.first));
    z72_diagnostics_u32(log,"reject_gap",LOAD(eye_gate.gap));
    z72_diagnostics_u32(log,"reject_parent",LOAD(eye_gate.parent));
    z72_diagnostics_u32(log,"reject_shift",LOAD(eye_gate.shift));
    z72_diagnostics_u32(log,"reject_weak",LOAD(eye_gate.weak));
    z72_diagnostics_u32(log,"joint_hits",LOAD(joint_hits));
    z72_diagnostics_u32(log,"peer_timeouts",LOAD(peer_timeouts));
#define DURATION(prefix,value) do { \
    u32 runs=LOAD(value.runs),total=LOAD(value.total_ms); \
    z72_diagnostics_u32(log,prefix "runs",runs); \
    z72_diagnostics_u32(log,prefix "total_ms",total); \
    z72_diagnostics_u32(log,prefix "max_ms",LOAD(value.max_ms)); \
    z72_diagnostics_u32(log,prefix "avg_ms",runs ? z72_subject_af_div(total,runs) : 0); \
} while (0)
    DURATION("",eye_time);
    DURATION("joint_",joint_time);
    DURATION("local_",local_time);
    DURATION("peer_",peer_time);
    DURATION("frame_",frame_time);
#undef DURATION
}

const struct z72_diagnostics_source bird_timing_diagnostics={"bird_eye",bird_collect_timing};

#endif
