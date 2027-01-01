/* SPDX-License-Identifier: MIT */
/* H+ on C 1.70-r5 with the mechanical or electronic front-curtain shutter.
 * Only the time between pictures and the processor that takes each one change.
 * Shutter, readout and saving stay stock. */
#include "hplus.h"
#include "features.h"
#include "subject_af_peer.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)

enum {
    MECHANICAL_MS=71, FRONT_CURTAIN_MS=77
};

static u32 period;

/* The type chosen for the next picture. Auto is already resolved here. */
static u32 shutter_type(void) { return CALL(0x1026bc61u,u32,void)(); }

/* With the front curtain the sensor is ready again only some time after each
 * readout. On a camera at 1/1000 s pictures came every 74 to 78 ms, however
 * short the interval asked for, and evenly when asked for 78 ms. */
static u32 boost_ms(u32 type)
{
    return type==HPLUS_MECHANICAL ? MECHANICAL_MS : FRONT_CURTAIN_MS;
}

/* C 1.70 selects H+ rates 7, 8 or 9 according to depth and AF mode.
 * Reject the special low-rate override and the native zero result. */
static int normal_rate(u32 rate,u32 stock)
{
    return (rate==9 && stock==100) || (rate==8 && stock==111) ||
           (rate==7 && stock==125);
}

/* The release task asks twice just before it starts a picture. The answer is
 * the time to the next one. Two requests within 75 ms after the start only
 * describe that picture. */
u32 mechanical_hplus_interval(u32 caller,u32 rate,u32 depth,u32 stock)
{
    (void)depth;
    if (!normal_rate(rate,stock)) return stock;
    if (caller==0x1022b576u) {
        u32 type=shutter_type();
        u32 boost=type<=HPLUS_FRONT_CURTAIN && hplus_enabled(type) && hplus_burst();
        int ready=boost && z72_subject_af_reserve_for_burst();
        hplus_turns(boost);
        u32 target=ready && hplus_room() ? boost_ms(type) : stock;
        STORE(period,target);
        if (boost) hplus_record(type,stock,target);
    } else if (caller!=0x1022b59cu && caller!=0x1031f0beu && caller!=0x10398e60u) {
        return stock;
    }
    u32 target=LOAD(period);
    return target && target<stock && hplus_boosted() ? target : stock;
}
