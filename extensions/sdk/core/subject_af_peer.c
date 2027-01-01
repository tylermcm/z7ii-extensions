/* SPDX-License-Identifier: MIT */
#include "subject_af_peer.h"
#include "host_version.h"
#include "slave_peer.h"
#include "subject_af.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

/* The subject worker accepts snapshots up to 125 ms old and its tracking
 * handoff rejects results older than 650 ms. Leave room for that handoff. */
enum { PEER_WAIT_MS=500, PEER_POLL_MS=5, PEER_WAKE_ATTEMPTS=3 };
enum { PEER_JOB=1, PEER_EYE_JOB=2, PEER_READOUT=3, EYE_WAIT_MS=32 };
struct z72_subject_af_work;
enum peer_result { PEER_LOCAL,PEER_MISS,PEER_HIT,PEER_TIMEOUT,PEER_CANCELLED };
static struct z72_subject_af_mailbox *mailbox;
static int host_r5,peer_wake_supported;
static u32 sequence,peer_version,bird_peer_ready,peer_busy;

#include "subject_af_peer_timing.h"

static struct af_perf pet_perf;
static u32 pet_peer_skipped;

#ifdef Z72_BIRD_S4
static struct {
    u32 reports,body_pass,head_pass,eye_ran,eye_lock,last_state,last_geom_ok;
    u32 head_ge_m900,head_ge_m840,head_ge_m800,head_ge_m720,head_ge_m600;
    int32_t body_max_q9,head_max_q9,eye_max_q9;
    int32_t last_body_q9,last_head_q9,last_eye_l_q9,last_eye_r_q9;
} pet_diag = {.body_max_q9=-32768,.head_max_q9=-32768,.eye_max_q9=-32768};

static void pet_diag_record(const struct z72_subject_af_work *w)
{
    if (w->tag!=Z72_PET_WORK_TAG) return;
    int32_t body_q9=(int16_t)(w->rows&0xffffu);
    int32_t head_q9=(int16_t)(w->rows>>16);
    int32_t eye_l_q9=(int16_t)(w->assisted&0xffffu);
    int32_t eye_r_q9=(int16_t)(w->assisted>>16);
    u32 flags=w->core_mask;
    __atomic_add_fetch(&pet_diag.reports,1u,__ATOMIC_RELAXED);
    if (flags&1u) __atomic_add_fetch(&pet_diag.body_pass,1u,__ATOMIC_RELAXED);
    if (flags&2u) __atomic_add_fetch(&pet_diag.head_pass,1u,__ATOMIC_RELAXED);
    if (flags&4u) {
        __atomic_add_fetch(&pet_diag.eye_ran,1u,__ATOMIC_RELAXED);
        int32_t em=(eye_l_q9+eye_r_q9)>>1;
        if (em>pet_diag.eye_max_q9) pet_diag.eye_max_q9=em;
    }
    if (flags&8u) __atomic_add_fetch(&pet_diag.eye_lock,1u,__ATOMIC_RELAXED);
    if (head_q9>=-900) __atomic_add_fetch(&pet_diag.head_ge_m900,1u,__ATOMIC_RELAXED);
    if (head_q9>=-840) __atomic_add_fetch(&pet_diag.head_ge_m840,1u,__ATOMIC_RELAXED);
    if (head_q9>=-800) __atomic_add_fetch(&pet_diag.head_ge_m800,1u,__ATOMIC_RELAXED);
    if (head_q9>=-720) __atomic_add_fetch(&pet_diag.head_ge_m720,1u,__ATOMIC_RELAXED);
    if (head_q9>=-600) __atomic_add_fetch(&pet_diag.head_ge_m600,1u,__ATOMIC_RELAXED);
    if (body_q9>pet_diag.body_max_q9) pet_diag.body_max_q9=body_q9;
    if (head_q9>pet_diag.head_max_q9) pet_diag.head_max_q9=head_q9;
    pet_diag.last_body_q9=body_q9;
    pet_diag.last_head_q9=head_q9;
    pet_diag.last_eye_l_q9=eye_l_q9;
    pet_diag.last_eye_r_q9=eye_r_q9;
    pet_diag.last_geom_ok=(flags>>4)&1u;
    pet_diag.last_state=(flags>>5)&3u;
}

static void pet_diag_i32(struct z72_diagnostic_log *log,const char *key,int32_t v)
{
    char buf[16];
    int n=0;
    u32 u;
    if (v<0) { buf[n++]='-'; u=0u-(u32)v; } else { u=(u32)v; }
    char tmp[12];
    int m=0;
    do { tmp[m++]=(char)('0'+(u%10u)); u/=10u; } while (u && m<12);
    while (m>0) buf[n++]=tmp[--m];
    buf[n]='\0';
    z72_diagnostics_text(log,key,buf);
}
#endif

#ifdef Z72_BIRD_S4
/* Written and read on the main AF worker, only for completed bird replies. */
static struct z72_subject_af_work bird_work;
const struct z72_subject_af_work *z72_subject_af_bird_work(void) { return &bird_work; }
static struct z72_subject_af_peer_eye bird_eye;
const struct z72_subject_af_peer_eye *z72_subject_af_bird_eye(void) { return &bird_eye; }
/* Only the full-frame worker owns this snapshot. Eye replies are caller-owned. */
static struct z72_subject_af_work people_work;
const struct z72_subject_af_work *z72_subject_af_people_work(void) { return &people_work; }
#endif

int z72_subject_af_bird_peer_ready(void)
{
    return __atomic_load_n(&bird_peer_ready,__ATOMIC_ACQUIRE);
}

static struct z72_subject_af_mailbox *connect_peer(void)
{
    if (!host_r5) host_r5=z72_host_detect()==Z72_HOST_R5 ? 1 : -1;
    if (host_r5!=1) return 0;
    const volatile struct z72_slave_peer_header *header=z72_slave_peer_image();
    if (!header) return 0;
    z72_slave_peer_invalidate(header,sizeof(*header));
    u32 version=header->version;
    if (header->protocol!=Z72_SUBJECT_AF_PEER_PROTOCOL ||
        version<Z72_SUBJECT_AF_PEER_BIRD_V1 || version>Z72_SUBJECT_AF_PEER_VERSION ||
        header->bytes!=sizeof(struct z72_subject_af_mailbox)) return 0;
    struct z72_subject_af_mailbox *candidate=z72_slave_peer_alias((u32)header->mailbox,sizeof(*candidate));
    u32 offset=(u32)candidate-(u32)header;
    if (!candidate || offset<64u || offset>Z72_SLAVE_MAX_IMAGE-sizeof(*candidate)) return 0;
    peer_version=version;
    peer_wake_supported=z72_slave_peer_wake_supported(header);
    __atomic_store_n(&bird_peer_ready,1,__ATOMIC_RELEASE);
    return candidate;
}

static enum peer_result peer_detect(enum z72_subject_af_model model,const unsigned char *frame,
                                   const struct z72_subject_af_roi *roi,u32 epoch,u32 source_tick,int (*current)(u32),
                                   struct z72_subject_af_hit *hit,struct af_peer_sample *sample,
                                   struct z72_subject_af_work *eyes)
{
    if (!mailbox) mailbox=connect_peer();
    if (!mailbox || (peer_version==Z72_SUBJECT_AF_PEER_BIRD_V1 && model!=Z72_SUBJECT_AF_BIRD) ||
        (peer_version<Z72_SUBJECT_AF_PEER_PEOPLE_V3 && model==Z72_SUBJECT_AF_PEOPLE) ||
        (peer_version<Z72_SUBJECT_AF_PEER_PET_V4 && model==Z72_SUBJECT_AF_PET) ||
        (eyes && peer_version<Z72_SUBJECT_AF_PEER_EYES_V5))
        return PEER_LOCAL;

    volatile struct z72_subject_af_peer_reply *reply=&mailbox->reply;
    z72_slave_peer_invalidate(reply,sizeof(*reply));
    /* A timed-out or cancelled request can still own the remote pixels. */
    if (reply->sequence!=sequence) {
        if (eyes) return PEER_LOCAL;
        if (peer_wake_supported) z72_slave_peer_notify();
#ifdef Z72_BIRD_S4
        /* Don't run a second full-frame network on the GUI SoC while the
         * peer is still busy with a previous request. */
        if (model==Z72_SUBJECT_AF_BIRD || model==Z72_SUBJECT_AF_PEOPLE) return PEER_CANCELLED;
#endif
        return PEER_LOCAL;
    }
    if (!++sequence) ++sequence;
    u32 start=z72_subject_af_tick();
    u32 perf_start=sample ? af_perf_us() : 0;
    u32 bytes=sizeof(mailbox->pixels);
#ifdef Z72_BIRD_S4
    if (eyes) bytes=sizeof(struct z72_people_eye_input);
#endif
    CALL(0x10360f44u,void,void *,const void *,u32)(mailbox->pixels,frame,bytes);
    z72_slave_peer_clean(mailbox->pixels,bytes);
    mailbox->request.roi=*roi;
    mailbox->request.model=model;
    mailbox->request.epoch=epoch;
    mailbox->request.source_tick=source_tick;
    __asm__ volatile("dmb sy" ::: "memory");
    mailbox->request.sequence=sequence;
    z72_slave_peer_clean(&mailbox->request,sizeof(mailbox->request));

    unsigned wake_attempts=peer_wake_supported ? PEER_WAKE_ATTEMPTS : 0;
    for (;;) {
        z72_slave_peer_invalidate(reply,sizeof(*reply));
        if (!current(epoch)) return PEER_CANCELLED;
        u32 elapsed=z72_subject_af_tick()-start;
        if (elapsed>=PEER_WAIT_MS) return PEER_TIMEOUT;
        if (reply->sequence==sequence) {
            __asm__ volatile("dmb sy" ::: "memory");
            if (sample) {
                sample->roundtrip_us=af_perf_us()-perf_start;
                sample->slave_report=reply->inference_tag==Z72_SUBJECT_AF_TIMING_TAG;
                if (sample->slave_report) sample->slave_ticks=reply->inference_ticks;
            }
#ifdef Z72_BIRD_S4
            if (model==Z72_SUBJECT_AF_BIRD) {
                bird_work=reply->work;
                bird_eye=reply->eye;
            }
            if (eyes) {
                *eyes=reply->work;
                return reply->found ? PEER_HIT : PEER_MISS;
            }
            if (model==Z72_SUBJECT_AF_PEOPLE) people_work=reply->work;
            if (model==Z72_SUBJECT_AF_PET) { struct z72_subject_af_work pw=reply->work; pet_diag_record(&pw); }
#endif
            if (!reply->found) return PEER_MISS;
            *hit=reply->hit;
            return PEER_HIT;
        }
        /* Do not queue an eye crop behind a stalled service. The outstanding
         * sequence still owns the remote buffer while the main E6 runs S2. */
        if (eyes && elapsed>=EYE_WAIT_MS) return PEER_TIMEOUT;
        if (wake_attempts) {
            --wake_attempts;
            if (z72_slave_peer_notify()) wake_attempts=0;
        }
        /* R1 portrait inference averaged 44 ms. Poll more closely only
         * around completion, leaving the other models on their old cadence. */
        u32 delay=model==Z72_SUBJECT_AF_PEOPLE && elapsed>=25u && elapsed<65u ? 1u : PEER_POLL_MS;
        if (eyes) delay=2u;
        CALL(0x103dc539u,void,u32)(delay);
    }
}

/* Let the last readout finish even if the buffer guard drops the boost.
 * The longest gap observed after a failed readout was 420 ms. */
static u32 last_burst;
int z72_subject_af_burst_active(void)
{
    u32 last=__atomic_load_n(&last_burst,__ATOMIC_ACQUIRE);
    return last && (z72_subject_af_tick()|1u)-last<600u;
}

int z72_subject_af_reserve_for_burst(void)
{
    __atomic_store_n(&last_burst,z72_subject_af_tick()|1u,__ATOMIC_RELEASE);
    u32 owner=0;
    if (!__atomic_compare_exchange_n(&peer_busy,&owner,PEER_READOUT,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))
        return 0;
    /* A cancelled worker can leave a request running on the companion.
     * Never wait in the release task or overwrite the remote request. */
    int ready=1;
    if (mailbox && sequence) {
        z72_slave_peer_invalidate(&mailbox->reply,sizeof(mailbox->reply));
        ready=mailbox->reply.sequence==sequence;
    }
    __atomic_store_n(&peer_busy,0,__ATOMIC_RELEASE);
    return ready;
}

/* A boosted H+ burst needs the second processor for every other picture. On a
 * camera, readouts failed when it also ran our detection. The main processor
 * takes over what it can. Its face search is too slow for the results to be used
 * (120 to 370 ms) and it has no pet model, so those two wait. */
static enum peer_result burst_route(enum z72_subject_af_model model)
{
    return model==Z72_SUBJECT_AF_PEOPLE || model==Z72_SUBJECT_AF_PET ? PEER_CANCELLED : PEER_LOCAL;
}

static enum peer_result try_peer(enum z72_subject_af_model model,const unsigned char *frame,
                                 const struct z72_subject_af_roi *roi,u32 epoch,u32 source_tick,int (*current)(u32),
                                 struct z72_subject_af_hit *hit,struct af_peer_sample *sample)
{
#ifdef Z72_BIRD_S4
    if (model==Z72_SUBJECT_AF_PEOPLE) people_work.tag=0;
#endif
    if (!current(epoch)) return PEER_CANCELLED;
    if (z72_subject_af_burst_active()) return burst_route(model);
    u32 owner=0;
    if (!__atomic_compare_exchange_n(&peer_busy,&owner,PEER_JOB,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) {
        if (owner==PEER_READOUT || z72_subject_af_burst_active()) return burst_route(model);
        return owner==PEER_EYE_JOB && model==Z72_SUBJECT_AF_PEOPLE ? PEER_CANCELLED : PEER_LOCAL;
    }
    /* A release can start between the fast check and acquiring peer_busy. */
    enum peer_result result=z72_subject_af_burst_active() ? burst_route(model) :
        peer_detect(model,frame,roi,epoch,source_tick,current,hit,sample,0);
    __atomic_store_n(&peer_busy,0,__ATOMIC_RELEASE);
    return result;
}

#ifdef Z72_BIRD_S4
enum z72_eye_route z72_people_eye_try(const struct z72_people_eye_input *input,
                                    const struct z72_subject_af_roi *roi,u32 epoch,
                                    int (*current)(u32),struct z72_subject_af_work *eyes)
{
    if (!current(epoch)) return Z72_EYE_CANCELLED;
    if (z72_subject_af_burst_active()) return Z72_EYE_LOCAL;
    u32 owner=0;
    if (!__atomic_compare_exchange_n(&peer_busy,&owner,PEER_EYE_JOB,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))
        return Z72_EYE_LOCAL;
    enum peer_result result=z72_subject_af_burst_active() ? PEER_LOCAL :
        peer_detect(Z72_SUBJECT_AF_PEOPLE,(const unsigned char *)input,roi,epoch,
                    Z72_PEOPLE_EYES_REQUEST,current,0,0,eyes);
    __atomic_store_n(&peer_busy,0,__ATOMIC_RELEASE);
    if (result==PEER_CANCELLED) return Z72_EYE_CANCELLED;
    if (result==PEER_LOCAL || result==PEER_TIMEOUT || eyes->tag!=Z72_PEOPLE_EYES_REQUEST)
        return Z72_EYE_LOCAL;
    return Z72_EYE_PEER;
}
#endif

int z72_subject_af_peer_infer_with_data(enum z72_subject_af_model model,const unsigned char *frame,
                                      const struct z72_subject_af_roi *roi,u32 epoch,u32 request_data,
                                      int (*current)(u32),struct z72_subject_af_hit *hit)
{
    enum peer_result result=try_peer(model,frame,roi,epoch,request_data,current,hit,0);
    return result==PEER_LOCAL ? -1 : result==PEER_HIT;
}

int z72_pet_af_peer_infer(const unsigned char *frame,const struct z72_subject_af_roi *roi,
                         u32 epoch,u32 mode,int (*current)(u32),struct z72_subject_af_hit *hit)
{
    struct af_peer_sample sample={0};
    enum peer_result result=try_peer(Z72_SUBJECT_AF_PET,frame,roi,epoch,mode,current,hit,&sample);
    if (result==PEER_LOCAL) {
        __atomic_add_fetch(&pet_peer_skipped,1u,__ATOMIC_RELAXED);
        return -1;
    }
    af_record_perf(&pet_perf,result,0,&sample,result==PEER_HIT);
    return result==PEER_HIT ? 1 : result==PEER_MISS ? 0 : -1;
}

void z72_pet_af_peer_timing(struct z72_diagnostic_log *log)
{
    af_collect_perf(log,&pet_perf);
    z72_diagnostics_u32(log,"peer_skipped",__atomic_load_n(&pet_peer_skipped,__ATOMIC_RELAXED));
#ifdef Z72_BIRD_S4
    z72_diagnostics_u32(log,"dbg_reports",__atomic_load_n(&pet_diag.reports,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_body_pass",__atomic_load_n(&pet_diag.body_pass,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_pass",__atomic_load_n(&pet_diag.head_pass,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_eye_ran",__atomic_load_n(&pet_diag.eye_ran,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_eye_lock",__atomic_load_n(&pet_diag.eye_lock,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_ge_m900",__atomic_load_n(&pet_diag.head_ge_m900,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_ge_m840",__atomic_load_n(&pet_diag.head_ge_m840,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_ge_m800",__atomic_load_n(&pet_diag.head_ge_m800,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_ge_m720",__atomic_load_n(&pet_diag.head_ge_m720,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"dbg_head_ge_m600",__atomic_load_n(&pet_diag.head_ge_m600,__ATOMIC_RELAXED));
    pet_diag_i32(log,"dbg_body_max_q9",pet_diag.body_max_q9);
    pet_diag_i32(log,"dbg_head_max_q9",pet_diag.head_max_q9);
    pet_diag_i32(log,"dbg_eye_max_q9",pet_diag.eye_max_q9);
    pet_diag_i32(log,"dbg_last_body_q9",pet_diag.last_body_q9);
    pet_diag_i32(log,"dbg_last_head_q9",pet_diag.last_head_q9);
    pet_diag_i32(log,"dbg_last_eye_l_q9",pet_diag.last_eye_l_q9);
    pet_diag_i32(log,"dbg_last_eye_r_q9",pet_diag.last_eye_r_q9);
    z72_diagnostics_u32(log,"dbg_last_geom_ok",pet_diag.last_geom_ok);
    z72_diagnostics_u32(log,"dbg_last_state",pet_diag.last_state);
#endif
}

int z72_subject_af_run_detector(const struct z72_subject_af_detector *detector,const unsigned char *frame,
                                const struct z72_subject_af_roi *roi,u32 epoch,u32 source_tick,
                                struct z72_subject_af_hit *hit)
{
    enum z72_subject_af_model model=detector->peer_model;
#ifdef Z72_BIRD_S4
    u32 start=detector->timing ? z72_subject_af_tick() : 0;
#endif
    struct af_perf *perf=model==Z72_SUBJECT_AF_AIRCRAFT ? &aircraft_perf :
                         model==Z72_SUBJECT_AF_VEHICLE ? &vehicle_perf : 0;
    struct af_peer_sample sample={0};
    enum peer_result peer=model ? try_peer(model,frame,roi,epoch,source_tick,z72_subject_af_current,hit,
                                           perf ? &sample : 0) : PEER_LOCAL;
    if (peer==PEER_CANCELLED) {
        if (perf) af_record_perf(perf,peer,0,&sample,0);
        return 0;
    }
    u32 local_start=perf && peer==PEER_LOCAL ? af_perf_us() : 0;
    int result=peer==PEER_LOCAL ? detector->detect(frame,roi,epoch,hit) : peer==PEER_HIT;
    if (perf) {
        u32 local_us=peer==PEER_LOCAL ? af_perf_us()-local_start : 0;
        af_record_perf(perf,peer,local_us,&sample,result>0);
    }
#ifdef Z72_BIRD_S4
    if (model==Z72_SUBJECT_AF_BIRD && peer==PEER_LOCAL) {
        bird_work=(struct z72_subject_af_work){.target=result};
        result=result!=0;
    }
#endif
#ifdef Z72_BIRD_S4
    u32 detect_ms=detector->timing ? z72_subject_af_tick()-start : 0;
#endif
    if (result>0 && detector->refine) {
        if (!z72_subject_af_current(epoch)) return 0;
        detector->refine(frame,roi,hit);
        if (!z72_subject_af_current(epoch)) return 0;
    }
#ifdef Z72_BIRD_S4
    if (detector->timing)
        detector->timing(detect_ms,z72_subject_af_tick()-start,peer==PEER_LOCAL,peer==PEER_TIMEOUT,result>0);
#endif
    return result;
}
