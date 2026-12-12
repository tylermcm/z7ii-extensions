/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_H
#define Z72_SUBJECT_AF_H

#include "subject_af_types.h"
#include "subject_af_peer.h"
#include "z72.h"

enum {
    Z72_SUBJECT_AF_FOCUS=0x56b, Z72_SUBJECT_AF_AREA=0x56c,
    Z72_SUBJECT_AF_WIDE_SUBJECT=0x58a, Z72_SUBJECT_AF_AUTO_SUBJECT=0x58b,
    Z72_SUBJECT_AF_WIDE=4, Z72_SUBJECT_AF_AUTO=6, Z72_SUBJECT_AF_BACKING=1
};

struct z72_subject_af_box { unsigned x,y,width,height; };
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
    enum z72_subject_af_model peer_model;
};

struct z72_subject_af_task { z72_u32 descriptor[7],control[8],started; };
int z72_subject_af_start_task(struct z72_subject_af_task *task,unsigned affinity,void (*entry)(void *));
int z72_subject_af_prepare(void);
void z72_subject_af_set(const struct z72_subject_af_detector *detector,z72_u32 area);
/* Read-only observer of every recognition job (C 1.70 jobs 200/203), called on
 * the recognition task after the candidates are final. One observer. */
int z72_subject_af_observe(void (*watch)(z72_u32 job));
int z72_subject_af_active(const struct z72_subject_af_detector *detector);
int z72_subject_af_custom_mode(void);
__attribute__((visibility("hidden"))) int z72_subject_af_current(z72_u32 epoch);
int z72_subject_af_take_frame(const struct z72_subject_af_detector *detector,unsigned char *pixels,
                             struct z72_subject_af_frame *frame,z72_u32 *age,z72_u32 max_age);
int z72_subject_af_frame_current(const struct z72_subject_af_frame *frame,struct z72_subject_af_roi *roi);
int z72_subject_af_roi_get(z72_u32 area,struct z72_subject_af_roi *roi);
int z72_subject_af_make_box(const struct z72_subject_af_hit *hit,unsigned width,unsigned height,
                           struct z72_subject_af_box *box);

static inline int z72_subject_af_focus_supported(z72_u32 mode) { return mode==1 || mode==2; }
static inline z72_u32 z72_subject_af_tick(void) { return ((z72_u32 (*)(void))0x1062e59du)(); }
#endif
