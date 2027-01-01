/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "subject_areas.h"

typedef z72_u32 u32;

static u32 decode(const struct z72_subject_areas *pair,u32 code)
{
    return code==pair->wide ? Z72_SUBJECT_AF_WIDE : code==pair->automatic ? Z72_SUBJECT_AF_AUTO : 0;
}

int z72_subject_areas_valid(const struct z72_subject_areas *pair,u32 value)
{
    u32 photo=value&7u,movie=value>>Z72_AF_MOVIE_SHIFT;
    return !(value&~(Z72_AF_SELECTION_MASK|pair->legacy_mask)) &&
        (!photo || decode(pair,photo)) && (!movie || decode(pair,movie));
}

static void deactivate(struct z72_subject_areas *pair)
{
    if (pair->active) z72_subject_af_set(pair->detector,0,pair->bank);
    pair->active=0;
}

int z72_subject_areas_restore(struct z72_subject_areas *pair,u32 value)
{
    if (pair->changing) return 0;
    deactivate(pair);
    pair->saved=value;
    pair->pending[Z72_AF_PHOTO]=decode(pair,value&7u);
    pair->pending[Z72_AF_MOVIE]=decode(pair,value>>Z72_AF_MOVIE_SHIFT);
    return 1;
}

static int save(struct z72_subject_areas *pair,u32 bank,u32 area)
{
    u32 shift=bank*Z72_AF_MOVIE_SHIFT;
    u32 code=area==Z72_SUBJECT_AF_WIDE ? pair->wide : area==Z72_SUBJECT_AF_AUTO ? pair->automatic : 0;
    u32 value=(pair->saved&~(7u<<shift))|(code<<shift);
    if (value!=pair->saved && !extension_settings_save(pair->file,value)) return 0;
    pair->saved=value;
    pair->pending[bank]=0;
    return 1;
}

static int matches(u32 bank,u32 area)
{
    return z72_af_available(bank) && z72_af_area(bank)==area &&
        z72_af_subject(bank,area)==Z72_SUBJECT_AF_BACKING;
}

static void activate(struct z72_subject_areas *pair,u32 bank,u32 area)
{
    if (pair->active && pair->bank!=bank) pair->pending[pair->bank]=pair->active;
    pair->active=area;
    pair->bank=bank;
    pair->pending[bank]=0;
    z72_subject_af_set(pair->detector,area,bank);
}

int z72_subject_areas_select(struct z72_subject_areas *pair,u32 bank,u32 area)
{
    if (pair->changing || !z72_af_available(bank) || !pair->prepare() || z72_af_bank()!=bank) return 0;
    u32 prop=z72_af_area_property(bank),subject=z72_af_subject_property(bank,area);
    u32 old_area=z72_af_read(prop),old_subject=z72_af_read(subject);
    pair->changing=1;
    int ok=z72_af_write(prop,area) && z72_af_write(subject,Z72_SUBJECT_AF_BACKING) &&
        z72_af_bank()==bank && save(pair,bank,area);
    if (ok) activate(pair,bank,area);
    else {
        z72_af_write(subject,old_subject);
        z72_af_write(prop,old_area);
    }
    pair->changing=0;
    return ok;
}

int z72_subject_areas_leave(struct z72_subject_areas *pair,u32 bank)
{
    if (pair->changing || !save(pair,bank,0)) return 0;
    if (pair->bank==bank) deactivate(pair);
    return 1;
}

int z72_subject_areas_selected(const struct z72_subject_areas *pair,u32 bank,u32 area)
{
    return !pair->changing && pair->active==area && pair->bank==bank &&
        matches(bank,area) && z72_subject_af_active(pair->detector);
}

void z72_subject_areas_update(struct z72_subject_areas *pair)
{
    if (pair->changing || (!pair->active && !pair->pending[0] && !pair->pending[1])) return;
    u32 bank=z72_photo_af_owner_bank();
    if (pair->borrowed) {
        if (bank==Z72_AF_MOVIE && z72_c_photo_settings() && matches(bank,pair->active)) return;
        deactivate(pair);
        pair->borrowed=0;
    }
    if (pair->active && bank!=pair->bank) {
        pair->pending[pair->bank]=pair->active;
        deactivate(pair);
    }
    if (bank==Z72_AF_SWITCHING) return;
    if (pair->active && !matches(bank,pair->active) && z72_af_bank()==bank) {
        deactivate(pair);
        save(pair,bank,0);
    }
    if (bank==Z72_AF_MOVIE && z72_c_photo_settings()) {
        /* The burst copied the area of a held button, not this one. */
        const u32 area=z72_photo_af_temporary() ? 0 : pair->pending[Z72_AF_PHOTO];
        if (!pair->active && area && z72_photo_af_live_ready() && matches(bank,area) &&
            !z72_photo_af_selected_target() && pair->prepare() && z72_af_bank()==bank) {
            const u32 saved=pair->pending[bank];
            activate(pair,bank,area);
            pair->borrowed=1;
            pair->pending[bank]=saved;
        }
        return;
    }
    u32 area=pair->pending[bank];
    if (area && z72_photo_af_live_ready() && matches(bank,area) && !z72_photo_af_selected_target() &&
        pair->prepare() && z72_af_bank()==bank) activate(pair,bank,area);
}
