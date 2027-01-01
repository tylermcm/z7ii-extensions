/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AREAS_H
#define Z72_SUBJECT_AREAS_H
#include "extension_settings.h"
#include "subject_af.h"

/* Low three bits retain the original per-detector encoding. USB also
 * has legacy assignments in bits 3..14. Old records start with movie off. */
enum { Z72_AF_MOVIE_SHIFT=16, Z72_AF_SELECTION_MASK=7u|(7u<<Z72_AF_MOVIE_SHIFT) };
struct z72_subject_areas {
    struct extension_settings_file *file;
    const struct z72_subject_af_detector *detector;
    int (*prepare)(void);
    z72_u32 wide,automatic,legacy_mask;
    z72_u32 saved,pending[2],active,bank;
    int changing,borrowed;
};

int z72_subject_areas_valid(const struct z72_subject_areas *pair,z72_u32 value);
int z72_subject_areas_restore(struct z72_subject_areas *pair,z72_u32 value);
int z72_subject_areas_select(struct z72_subject_areas *pair,z72_u32 bank,z72_u32 area);
int z72_subject_areas_leave(struct z72_subject_areas *pair,z72_u32 bank);
int z72_subject_areas_selected(const struct z72_subject_areas *pair,z72_u32 bank,z72_u32 area);
void z72_subject_areas_update(struct z72_subject_areas *pair);
#endif
