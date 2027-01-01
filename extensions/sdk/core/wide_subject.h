/* SPDX-License-Identifier: MIT */
#ifndef Z72_WIDE_SUBJECT_H
#define Z72_WIDE_SUBJECT_H
#include "z72.h"

enum { WIDE_SUBJECT_BIRDS=3,WIDE_SUBJECT_AIRCRAFT,WIDE_SUBJECT_VEHICLE,WIDE_SUBJECT_USB,WIDE_SUBJECT_UNIFIED,WIDE_SUBJECT_COUNT };

/* The provider owns recognition. The preset owns geometry and storage. */
struct wide_subject_provider {
    z72_u32 label,icon,backing_subject;
    int (*prepare)(void);
    const struct z72_subject_af_detector *detector;
};
int wide_register_subject(unsigned id,const struct wide_subject_provider *provider);
const struct wide_subject_provider *wide_subject_provider(unsigned id);
int wide_subject_available(unsigned id,z72_u32 bank);
#endif
