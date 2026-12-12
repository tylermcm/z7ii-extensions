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
    uint32_t model; /* Uses padding in the bird-only v1 request. */
};

struct z72_subject_af_peer_reply {
    volatile uint32_t sequence;
    uint32_t found;
    struct z72_subject_af_hit hit;
};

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
                                const struct z72_subject_af_roi *roi,uint32_t epoch,struct z72_subject_af_hit *hit);

#endif
