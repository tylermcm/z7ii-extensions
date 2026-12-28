/* SPDX-License-Identifier: MIT */
#include "subject_af_peer.h"
#include "people_twostage_infer.h"

#ifdef Z72_BIRD_S4
static void report_eyes(const struct eye_pair *eyes, unsigned mask, int standalone)
{
    struct z72_subject_af_work work;
    work.tag = standalone ? Z72_PEOPLE_EYES_REQUEST : PEOPLE_TS_TAG;
    work.rows = ((uint32_t)eyes->p[0].x & 0x3ffu) | (((uint32_t)eyes->p[0].y & 0x1ffu) << 10u);
    work.assisted = ((uint32_t)eyes->p[1].x & 0x3ffu) | (((uint32_t)eyes->p[1].y & 0x1ffu) << 10u);
    work.target = mask & 3u;
    work.core_mask = 1u;
    z72_subject_af_report_work(&work);
}
#endif

__attribute__((visibility("hidden"))) int z72_people_af_infer(
    const unsigned char *pixels, const struct z72_subject_af_roi *roi, struct z72_subject_af_hit *hit)
{
    struct face_hit box;
    struct eye_pair eyes = {0};
    unsigned eye_mask = 0u;
#if defined(Z72_SUBJECT_AF_SLAVE) && defined(Z72_BIRD_S4)
    const struct z72_subject_af_peer_request *request = z72_subject_af_request();
    if (z72_people_eye_request(request->model, request->source_tick)) {
        /* A late helper still owns the union after a full-frame timeout.
         * An untagged reply makes the master use its copy of the crop. */
        if (__atomic_load_n(&people_rows.state, __ATOMIC_ACQUIRE) != ROWS_IDLE) return 0;
        const struct z72_people_eye_input *input = (const void *)pixels;
        if (!z72_subject_af_contains(roi, input->x, input->y) ||
            input->width < 16u || input->width > 248u || input->height < 2u || input->height > 252u)
            return 0;
        box = (struct face_hit){input->x, input->y, input->width, input->height, 0};
        eye_mask = people_ts_crop_eyes(input->pixels, &box, &eyes);
        report_eyes(&eyes, eye_mask, 1);
        return eye_mask != 0;
    }
#endif
    if (!people_twostage_detect(pixels, roi, &box, &eyes, &eye_mask)) return 0;
#ifdef Z72_BIRD_S4
    report_eyes(&eyes, eye_mask, 0);
#endif
    *hit = (struct z72_subject_af_hit){
        z72_subject_af_fraction(box.x, 384), z72_subject_af_fraction(box.y, 256),
        z72_subject_af_fraction(box.width, 384), z72_subject_af_fraction(box.height, 256)
    };
    return 1;
}
