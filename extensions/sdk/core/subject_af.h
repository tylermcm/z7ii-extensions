/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_H
#define Z72_SUBJECT_AF_H

#include "subject_af_types.h"
#include "subject_af_peer.h"
#include "z72.h"

#include "af_mode.h"

struct z72_subject_af_box { unsigned x,y,width,height; };
/* Eye offsets are in 384x256 pixels relative to the tracked head. Only the
 * main worker produces them. The peer carries the parent box and its kind. */
struct z72_subject_af_eye {
    int16_t dx,dy;
    unsigned side;
#ifdef Z72_BIRD_S4
    unsigned target; /* Parent box, copied with this seed even without an eye. */
#endif
};
struct z72_subject_af_eye_output {
    struct z72_subject_af_eye point;
    z72_u32 submitted,no_stage;
#ifdef Z72_BIRD_S4
    z72_u32 auto_hook;
#endif
};
struct z72_subject_af_frame {
    z72_u32 epoch,tick,focus,area;
    struct z72_subject_af_roi roi;
};
struct z72_subject_af_detector {
    int (*detect)(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                  z72_u32 epoch,struct z72_subject_af_hit *hit);
    void (*reset)(void);
    void (*hint)(int x,int y);
    void (*idle)(void);
    int preview_candidates; /* Feed the native preview association while AF is idle. */
    unsigned max_patch,candidate_limit,fresh_fallback;
    /* External detectors pull the shared frame and supply their own result.
     * The display subscriber reads with image and source_tick set to null. */
    int (*read)(z72_u32 epoch,z72_u32 tick,const unsigned char *image,const struct z72_subject_af_roi *roi,
                struct z72_subject_af_hit *hit,z72_u32 *source_tick);
    void (*candidate_applied)(z72_u32 job,z72_u32 tick,z72_u32 source_tick,int af_on);
    /* Called on the main worker after either core produces a candidate. */
    void (*refine)(const unsigned char *image,const struct z72_subject_af_roi *roi,struct z72_subject_af_hit *hit);
#ifdef Z72_BIRD_S4
    /* Master elapsed times. A peer request includes the mailbox round trip. */
    void (*timing)(z72_u32 detect_ms,z72_u32 elapsed_ms,int local,int timeout,int found);
#endif
    enum z72_subject_af_model peer_model;
    struct z72_subject_af_eye_output *eye;
    int (*enabled)(z72_u32 bank);
    /* LOCAL means no confident class. verify can request one specialist
     * confirmation on the same frame before choosing the route. */
    enum z72_subject_af_model (*classify)(const unsigned char *,const struct z72_subject_af_roi *,
                                         enum z72_subject_af_model *verify);
};

static inline int z72_subject_af_detector_enabled(const struct z72_subject_af_detector *detector,z72_u32 bank)
{
    return !detector->enabled || detector->enabled(bank);
}

struct z72_subject_af_task { z72_u32 descriptor[7],control[8],started; };
int z72_subject_af_start_task(struct z72_subject_af_task *task,unsigned affinity,void (*entry)(void *));
int z72_subject_af_prepare(void);
void z72_subject_af_tracking_set(z72_u32 enabled);
int z72_subject_af_tracking_enabled(void);
void z72_subject_af_meter_install(void);
void z72_subject_af_meter_set(z72_u32 enabled);
int z72_subject_af_meter_enabled(void);
extern const struct z72_diagnostics_source z72_subject_af_meter_diagnostics;
void z72_subject_af_set(const struct z72_subject_af_detector *detector,z72_u32 area,z72_u32 bank);
/* Read-only observer of every recognition job (C 1.70 jobs 200/203), called on
 * the recognition task after the candidates are final. One observer. */
int z72_subject_af_observe(void (*watch)(z72_u32 job));
void z72_subject_af_invalidate(const struct z72_subject_af_detector *detector,z72_u32 bank);
int z72_subject_af_active(const struct z72_subject_af_detector *detector);
int z72_subject_af_custom_mode(void);
__attribute__((visibility("hidden"))) int z72_subject_af_current(z72_u32 epoch);
int z72_subject_af_take_frame(const struct z72_subject_af_detector *detector,unsigned char *pixels,
                             struct z72_subject_af_frame *frame,z72_u32 *age,z72_u32 max_age);
int z72_subject_af_frame_current(const struct z72_subject_af_frame *frame,struct z72_subject_af_roi *roi);
int z72_subject_af_roi_get(z72_u32 area,struct z72_subject_af_roi *roi);
/* Valid rows of the native luma plane. Inference and PTP retain the full canvas. */
unsigned z72_subject_af_luma_rows(z72_u32 epoch);
int z72_subject_af_make_box(const struct z72_subject_af_hit *hit,unsigned width,unsigned height,
                           struct z72_subject_af_box *box);

static inline z72_u32 z72_subject_af_tick(void) { return ((z72_u32 (*)(void))0x1062e59du)(); }
#endif
