/* SPDX-License-Identifier: MIT */
#include "wide_subject.h"
#include "subject_af.h"

static const struct wide_subject_provider *providers[WIDE_SUBJECT_COUNT-WIDE_SUBJECT_BIRDS];

int wide_register_subject(unsigned id,const struct wide_subject_provider *provider)
{
    if (id<WIDE_SUBJECT_BIRDS || id>=WIDE_SUBJECT_COUNT || wide_subject_provider(id)) return 0;
    providers[id-WIDE_SUBJECT_BIRDS]=provider;
    return 1;
}

const struct wide_subject_provider *wide_subject_provider(unsigned id)
{
    return id>=WIDE_SUBJECT_BIRDS && id<WIDE_SUBJECT_COUNT ? providers[id-WIDE_SUBJECT_BIRDS] : 0;
}

int wide_subject_available(unsigned id,z72_u32 bank)
{
    if (id<WIDE_SUBJECT_BIRDS) return 1;
    const struct wide_subject_provider *provider=wide_subject_provider(id);
    return provider && z72_subject_af_detector_enabled(provider->detector,bank);
}
