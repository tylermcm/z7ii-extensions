/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_PEER_H
#define Z72_SUBJECT_AF_PEER_H

#include "subject_af_types.h"

#define Z72_SUBJECT_AF_PEER_PROTOCOL 0x46414442u
enum { Z72_SUBJECT_AF_PEER_BIRD_V1=1u, Z72_SUBJECT_AF_PEER_V2=2u, Z72_SUBJECT_AF_PEER_VERSION=3u };

enum z72_subject_af_model {
    Z72_SUBJECT_AF_LOCAL, Z72_SUBJECT_AF_BIRD, Z72_SUBJECT_AF_AIRCRAFT, Z72_SUBJECT_AF_VEHICLE,
    Z72_SUBJECT_AF_PEOPLE, Z72_SUBJECT_AF_MODEL_COUNT
};

struct z72_subject_af_peer_request {
    volatile uint32_t sequence;
    struct z72_subject_af_roi roi;
    uint32_t model;
    /* Bird history uses capture time, not the variable completion time. */
    uint32_t epoch,source_tick;
};
_Static_assert(sizeof(struct z72_subject_af_peer_request)<=64,"AF request must fit one cache line");

#ifdef Z72_BIRD_S4
/* Target kind and run totals fit in the existing reply cache line. */
struct z72_subject_af_work {
    uint32_t tag,rows,assisted,core_mask,target;
};
enum { Z72_BIRD_HEAD=1, Z72_BIRD_BODY, Z72_BIRD_SMALL, Z72_BIRD_BODY_FOLLOW };
enum { Z72_BIRD_WORK_TAG=0x32445242u };
const struct z72_subject_af_peer_request *z72_subject_af_request(void);
void z72_subject_af_report_work(const struct z72_subject_af_work *work);
const struct z72_subject_af_work *z72_subject_af_bird_work(void);
const struct z72_subject_af_work *z72_subject_af_people_work(void);
#endif

struct z72_subject_af_peer_reply {
    volatile uint32_t sequence;
    uint32_t found;
    struct z72_subject_af_hit hit;
#ifdef Z72_BIRD_S4
    struct z72_subject_af_work work;
#endif
};
_Static_assert(sizeof(struct z72_subject_af_peer_reply)<=64,"AF reply must fit one cache line");

/* The master writes request/pixels; the slave writes reply. Each owner gets
 * whole cache lines. Both sides retain their buffers until completion. */
struct z72_subject_af_mailbox {
    _Alignas(64) struct z72_subject_af_peer_request request;
    _Alignas(64) struct z72_subject_af_peer_reply reply;
    _Alignas(64) unsigned char pixels[Z72_SUBJECT_AF_WIDTH*Z72_SUBJECT_AF_HEIGHT];
};

typedef int z72_subject_af_infer(const unsigned char *,const struct z72_subject_af_roi *,
                                struct z72_subject_af_hit *);
extern __attribute__((visibility("hidden"))) z72_subject_af_infer *const
    z72_subject_af_slave_models[Z72_SUBJECT_AF_MODEL_COUNT];

struct z72_subject_af_detector;
int z72_subject_af_bird_peer_ready(void);
/* Worker-only. Returns -1 if the companion or requested model is unavailable. */
int z72_subject_af_peer_infer(enum z72_subject_af_model model,const unsigned char *frame,
                              const struct z72_subject_af_roi *roi,uint32_t epoch,
                              int (*current)(uint32_t),struct z72_subject_af_hit *hit);
int z72_subject_af_run_detector(const struct z72_subject_af_detector *detector,const unsigned char *frame,
                                const struct z72_subject_af_roi *roi,uint32_t epoch,uint32_t source_tick,
                                struct z72_subject_af_hit *hit);

#endif
