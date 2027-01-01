/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "services.h"
#include "movie_mux_shadows.h"

#define WORD(address) (*(volatile z72_u32 *)(address))
enum { RECORD_SLOT=0xb1f5926cu };
static int needs_record,needs_mux;

static void record(z72_u32 events)
{
    const struct z72_movie_timing *timing=z72_active_movie_timing();
    if (timing) timing->record(events);
    else if (z72_services->movie_record) z72_services->movie_record(events);
    else ((void (*)(z72_u32))Z72_MOVIE_RECORD_NATIVE)(events);
}

int z72_movie_record_owned(void)
{
    return WORD(RECORD_SLOT)==(z72_u32)record;
}

enum { MROT_HEADER_SIZE=0x7c };
static const z72_u32 movie_rot_header_calls[][2]={
    {0x008u,0x10539665u}, {0x010u,0x10539485u}, {0x028u,0x105385fbu}, {0x034u,0x10537f63u},
    {0x046u,0x1053a855u}, {0x04eu,0x1053a8c5u}, {0x058u,0x10537bc7u}, {0x060u,0x105372bfu},
    {0x072u,0x10537219u},
};

static _Alignas(64) unsigned char movie_rot_header[MROT_HEADER_SIZE+sizeof(movie_rot_header_calls)+8];

int z72_movie_mux_owned(void)
{
    return WORD(MUX_TASK_SLOT)==((z72_u32)movie_mux_task|1u);
}

int z72_movie_mux_ensure(void)
{
    if (!needs_mux || WORD(Z72_MUX_CONTROL_SLOT)!=Z72_MUX_CONTROL) return 0;
    /* Native task registration can restore its handler after publication. */
    if (WORD(MUX_TASK_SLOT)==MUX_TASK_NATIVE) movie_mux_publish();
    return z72_movie_mux_owned();
}

static z72_u32 mux_finish(z72_u32 context,z72_u32 flags)
{
    z72_movie_before_mux_header(context);
    z72_movie_finish next=z72_services->movie_track ?
        (z72_movie_finish)((z72_u32)movie_rot_header|1u) : (z72_movie_finish)0x10539795u;
    const struct z72_movie_timing *timing=z72_active_movie_timing();
    return timing ? timing->finish(context,flags,next) : next(context,flags);
}

int z72_movie_dispatch_prepare(void)
{
    needs_record=z72_services->movie_record!=0;
    needs_mux=z72_services->movie_track!=0;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature *feature=z72_feature_registry[i];
        needs_record |= feature->movie_timing!=0;
        needs_mux |= feature->movie_timing!=0 || feature->before_mux_header!=0;
    }
    if (needs_record && WORD(RECORD_SLOT)!=Z72_MOVIE_RECORD_NATIVE) return 0;
    if (!needs_mux) return 1;
    /* With rotation off the native open, split and track writers remain intact. */
    if (!z72_services->movie_track)
        return movie_mux_prepare(0x104df30du,0x104dec8du,(z72_u32)mux_finish);
    if (copy_code(movie_rot_header,0x10539794u,MROT_HEADER_SIZE,0x32842c20u) ||
        !movie_mux_prepare((z72_u32)z72_services->movie_open,(z72_u32)z72_services->movie_split,
                           (z72_u32)mux_finish)) return 0;
    const z72_u32 stub=movie_mux_relocate(movie_rot_header,MROT_HEADER_SIZE,movie_rot_header_calls,
                                         sizeof(movie_rot_header_calls)/sizeof(movie_rot_header_calls[0]));
    write_call((z72_u32)movie_rot_header+0x01cu,stub,(z72_u32)z72_services->movie_track);
    clean_code(movie_rot_header,sizeof(movie_rot_header));
    return 1;
}

void z72_movie_dispatch_install(void)
{
    if (needs_record) __atomic_store_n(&WORD(RECORD_SLOT),(z72_u32)record,__ATOMIC_RELEASE);
    if (needs_mux) movie_mux_publish();
}
