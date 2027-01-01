/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_PEER_H
#define Z72_SUBJECT_AF_PEER_H

#include "subject_af_types.h"

#define Z72_SUBJECT_AF_PEER_PROTOCOL 0x46414442u
#define Z72_SUBJECT_AF_TIMING_TAG 0x324d5441u
enum { Z72_SUBJECT_AF_COUNTER_MHZ=48 };
enum {
    Z72_SUBJECT_AF_PEER_BIRD_V1=1u, Z72_SUBJECT_AF_PEER_V2=2u,
    Z72_SUBJECT_AF_PEER_PEOPLE_V3=3u, Z72_SUBJECT_AF_PEER_PET_V4=4u,
    Z72_SUBJECT_AF_PEER_EYES_V5=5u,
#ifdef Z72_BIRD_S4
    Z72_SUBJECT_AF_PEER_VERSION=Z72_SUBJECT_AF_PEER_EYES_V5
#else
    Z72_SUBJECT_AF_PEER_VERSION=Z72_SUBJECT_AF_PEER_PET_V4
#endif
};

enum z72_subject_af_model {
    Z72_SUBJECT_AF_LOCAL, Z72_SUBJECT_AF_BIRD, Z72_SUBJECT_AF_AIRCRAFT, Z72_SUBJECT_AF_VEHICLE,
    Z72_SUBJECT_AF_PEOPLE, Z72_SUBJECT_AF_PET, Z72_SUBJECT_AF_MODEL_COUNT
};

static inline int z72_subject_af_has_inference_timing(enum z72_subject_af_model model)
{
    return model==Z72_SUBJECT_AF_AIRCRAFT || model==Z72_SUBJECT_AF_VEHICLE || model==Z72_SUBJECT_AF_PET;
}

struct z72_subject_af_peer_request {
    volatile uint32_t sequence;
    struct z72_subject_af_roi roi;
    uint32_t model;
    /* Capture time for Bird, model-specific request data for People. */
    uint32_t epoch,source_tick;
};
_Static_assert(sizeof(struct z72_subject_af_peer_request)<=64,"AF request must fit one cache line");

#ifdef Z72_BIRD_S4
/* V5 reuses the People model slot. Only this tagged request carries a crop
 * in the first 2312 bytes of pixels. The mailbox offsets never change. */
enum { Z72_PEOPLE_EYES_REQUEST=0x35594550u };
struct __attribute__((may_alias)) z72_people_eye_input {
    uint16_t x,y,width,height;
    unsigned char pixels[48*48];
};
static inline int z72_people_eye_request(uint32_t model,uint32_t data)
{
    return model==Z72_SUBJECT_AF_PEOPLE && data==Z72_PEOPLE_EYES_REQUEST;
}

/* Target kind and run totals fit in the existing reply cache line. */
struct z72_subject_af_work {
    uint32_t tag,rows,assisted,core_mask,target;
};
enum z72_eye_route { Z72_EYE_PEER, Z72_EYE_LOCAL, Z72_EYE_CANCELLED };
enum z72_eye_route z72_people_eye_try(const struct z72_people_eye_input *input,
                                    const struct z72_subject_af_roi *roi,uint32_t epoch,
                                    int (*current)(uint32_t),struct z72_subject_af_work *eyes);
enum { Z72_BIRD_HEAD=1, Z72_BIRD_BODY, Z72_BIRD_SMALL, Z72_BIRD_BODY_FOLLOW };
enum { Z72_BIRD_WORK_TAG=0x32445242u, Z72_PET_WORK_TAG=0x32544550u };
const struct z72_subject_af_peer_request *z72_subject_af_request(void);
void z72_subject_af_report_work(const struct z72_subject_af_work *work);
const struct z72_subject_af_work *z72_subject_af_bird_work(void);
const struct z72_subject_af_work *z72_subject_af_people_work(void);
struct z72_subject_af_peer_eye {
    uint32_t tag;
    int16_t dx,dy;
    uint16_t side;
};
enum { Z72_BIRD_EYE_TAG=0x32455242u };
void z72_subject_af_report_eye(const struct z72_subject_af_peer_eye *eye);
const struct z72_subject_af_peer_eye *z72_subject_af_bird_eye(void);
#endif

struct z72_subject_af_peer_reply {
    volatile uint32_t sequence;
    uint32_t found;
    struct z72_subject_af_hit hit;
#ifdef Z72_BIRD_S4
    struct z72_subject_af_work work;
#endif
    /* Optional telemetry in the unused reply cache line tail. Legacy peers
     * and untimed models leave the tag unset. */
    uint32_t inference_ticks,inference_tag;
#ifdef Z72_BIRD_S4
    struct z72_subject_af_peer_eye eye;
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

_Static_assert(__builtin_offsetof(struct z72_subject_af_mailbox,reply)==64 &&
               __builtin_offsetof(struct z72_subject_af_mailbox,pixels)==128,
               "AF mailbox must retain its published layout");

typedef int z72_subject_af_infer(const unsigned char *,const struct z72_subject_af_roi *,
                                struct z72_subject_af_hit *);
extern __attribute__((visibility("hidden"))) z72_subject_af_infer *const
    z72_subject_af_slave_models[Z72_SUBJECT_AF_MODEL_COUNT];

struct z72_subject_af_detector;
struct z72_diagnostic_log;
int z72_subject_af_bird_peer_ready(void);
/* Reserve the companion for H+ readout. False while an earlier AF job drains. */
int z72_subject_af_reserve_for_burst(void);
int z72_subject_af_burst_active(void);
/* Worker-only. Returns -1 if the companion or requested model is unavailable. */
int z72_subject_af_peer_infer_with_data(enum z72_subject_af_model model,const unsigned char *frame,
                                      const struct z72_subject_af_roi *roi,uint32_t epoch,uint32_t request_data,
                                      int (*current)(uint32_t),struct z72_subject_af_hit *hit);
static inline int z72_subject_af_peer_infer(enum z72_subject_af_model model,const unsigned char *frame,
                                            const struct z72_subject_af_roi *roi,uint32_t epoch,
                                            int (*current)(uint32_t),struct z72_subject_af_hit *hit)
{
    return z72_subject_af_peer_infer_with_data(model,frame,roi,epoch,0,current,hit);
}
int z72_subject_af_run_detector(const struct z72_subject_af_detector *detector,const unsigned char *frame,
                                const struct z72_subject_af_roi *roi,uint32_t epoch,uint32_t source_tick,
                                struct z72_subject_af_hit *hit);
/* The pet worker runs the model on the companion. -1 means no result to consume. */
int z72_pet_af_peer_infer(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                         uint32_t epoch,uint32_t mode,int (*current)(uint32_t),struct z72_subject_af_hit *hit);
void z72_pet_af_peer_timing(struct z72_diagnostic_log *log);

#endif
