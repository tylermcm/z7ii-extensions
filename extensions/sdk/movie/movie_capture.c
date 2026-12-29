/* SPDX-License-Identifier: MIT */
#include "movie_capture.h"
#include "frame_producers.h"

static z72_u32 modes;

static z72_u32 conflicts(enum z72_movie_mode mode)
{
    const z72_u32 recorders=Z72_MOVIE_RAW|Z72_MOVIE_NLOG;
    if (mode==Z72_MOVIE_OPEN_GATE) return recorders|Z72_MOVIE_SLOW|mode;
    return Z72_MOVIE_OPEN_GATE|(mode==Z72_MOVIE_SLOW ? mode : recorders);
}

int z72_movie_mode_available(enum z72_movie_mode mode)
{
    return !(__atomic_load_n(&modes,__ATOMIC_ACQUIRE)&conflicts(mode));
}

int z72_movie_mode_claimed(enum z72_movie_mode mode)
{
    return (__atomic_load_n(&modes,__ATOMIC_ACQUIRE)&mode)!=0;
}

int z72_movie_mode_claim(enum z72_movie_mode mode)
{
    z72_u32 old=__atomic_load_n(&modes,__ATOMIC_ACQUIRE);
    do {
        if (old&conflicts(mode)) return 0;
    } while (!__atomic_compare_exchange_n(&modes,&old,old|mode,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
    return 1;
}

void z72_movie_mode_release(enum z72_movie_mode mode)
{
    __atomic_fetch_and(&modes,~(z72_u32)mode,__ATOMIC_RELEASE);
}

int z72_movie_hook_replace(z72_u32 slot,z72_u32 expected,z72_u32 replacement)
{
    volatile z72_u32 *target=z72_frame_target_slot(slot,expected);
    return target && __atomic_compare_exchange_n(target,&expected,replacement,0,
                                       __ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
}
