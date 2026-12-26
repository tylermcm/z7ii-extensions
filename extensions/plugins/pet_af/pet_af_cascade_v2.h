/* SPDX-License-Identifier: MIT */
/* Dual-threshold freestanding Q9 pet AF cascade policy (ARM Cortex-A7 safe, no float/libm).
 *
 * Separates "show a standby box" from "confirm Eye-AF lock":
 *   1. Display box threshold (head_v2, FPR~15% on expanded val): PET_HEAD_DISPLAY_GATE_Q9 = -735
 *      Prevents the real-device "0% box display" symptom caused by overly strict -616/-652 gates.
 *   2. Balanced Eye-AF lock (eye_v3 seed 72510, ~47% test cov, 67.3% both<=5px, 91.5% both<=10px):
 *      PET_EYE_LOCK_BALANCED_Q9 = 397 (logit +0.7755)
 *   3. Strict Eye-AF lock (eye_v3 seed 72510, ~25% test cov, 80.0% both<=5px, 97.8% both<=10px, 0.2% OI-hardneg FPR):
 *      PET_EYE_LOCK_STRICT_Q9 = 616 (logit +1.2034)
 */
#ifndef Z72_PET_AF_CASCADE_V2_H
#define Z72_PET_AF_CASCADE_V2_H

#include <stdint.h>

enum {
    PET_EYE_GRID = 16,
    PET_HEAD_STRICT_GATE_Q9   = -634, /* FPR  4.9% on expanded head-v2 val, recall 20.6% */
    PET_HEAD_BALANCED_GATE_Q9 = -694, /* FPR  9.9% on expanded head-v2 val, recall 29.4% */
    PET_HEAD_DISPLAY_GATE_Q9  = -735, /* FPR 15.0% on expanded head-v2 val, recall 34.8% */
    PET_EYE_LOCK_BALANCED_Q9  =  397, /* +0.7755 logit (50% cal budget, eye-v3 s72510) */
    PET_EYE_LOCK_STRICT_Q9    =  616, /* +1.2034 logit (30% cal budget, eye-v3 s72510) */
    PET_RERANK_HEAD_WEIGHT_Q8 =   77, /* ~0.30 * 256 */
    PET_RERANK_GEOM_PENALTY   = 1024, /* 2.0 * 512 (Q9) */
};

struct pet_eye_decode {
    int32_t peak_q9;   /* argmax Q9 logit */
    int32_t cell_x_q8; /* sub-pixel grid x in [0, 15] scaled by 256 */
    int32_t cell_y_q8; /* sub-pixel grid y in [0, 15] scaled by 256 */
};

/* Approximate exp(delta_q9 / 512) in Q8 for delta_q9 <= 0 (integer only, no libm).
 * Clamps below -4.0 logit (delta < -2048) to 0. */
static inline int32_t pet_exp_neg_q8(int32_t delta_q9)
{
    static const uint16_t lut[17] = {
        256, 199, 155, 121, 94, 73, 57, 44,
        35,  27,  21,  16,  13, 10,  8,  6, 5
    };
    if (delta_q9 >= 0) return 256;
    if (delta_q9 <= -2048) return 0;
    int32_t idx = (-delta_q9) >> 7; /* 128 Q9 = 0.25 logit step */
    if (idx >= 16) return lut[16];
    int32_t frac = (-delta_q9) & 127;
    return lut[idx] - (((lut[idx] - lut[idx + 1]) * frac) >> 7);
}

/* Local 3x3 integer soft-argmax around the 16x16 argmax peak. */
static inline struct pet_eye_decode pet_eye_decode_subpixel(const int16_t *map_16x16)
{
    int32_t best = -32768;
    int best_r = 0, best_c = 0;
    for (int r = 0; r < PET_EYE_GRID; ++r) {
        for (int c = 0; c < PET_EYE_GRID; ++c) {
            int32_t v = map_16x16[r * PET_EYE_GRID + c];
            if (v > best) {
                best = v;
                best_r = r;
                best_c = c;
            }
        }
    }
    int r0 = best_r > 0 ? best_r - 1 : 0;
    int r1 = best_r + 1 < PET_EYE_GRID ? best_r + 1 : PET_EYE_GRID - 1;
    int c0 = best_c > 0 ? best_c - 1 : 0;
    int c1 = best_c + 1 < PET_EYE_GRID ? best_c + 1 : PET_EYE_GRID - 1;

    int32_t wsum = 0, xsum = 0, ysum = 0;
    for (int r = r0; r <= r1; ++r) {
        for (int c = c0; c <= c1; ++c) {
            int32_t w = pet_exp_neg_q8((int32_t)map_16x16[r * PET_EYE_GRID + c] - best);
            wsum += w;
            xsum += w * (c << 8);
            ysum += w * (r << 8);
        }
    }
    struct pet_eye_decode out = {
        .peak_q9 = best,
        .cell_x_q8 = wsum > 0 ? xsum / wsum : (best_c << 8),
        .cell_y_q8 = wsum > 0 ? ysum / wsum : (best_r << 8),
    };
    return out;
}

/* Check symmetric inter-ocular spacing in [0.08, 0.90] of anchor side.
 * Removed strict dx sign check in r14 after real Z7II dog eye peaks hit +613 Q9 with 0 locks. */
static inline int pet_eye_geometry_ok(int32_t lx_px, int32_t ly_px,
                                      int32_t rx_px, int32_t ry_px,
                                      int32_t anchor_side_px)
{
    int32_t dx = rx_px - lx_px;
    int32_t dy = ry_px - ly_px;
    if (anchor_side_px < 10) return 0;
    int64_t dist2 = (int64_t)dx * dx + (int64_t)dy * dy;
    int64_t min_d = (int64_t)(anchor_side_px * 8) / 100;
    int64_t max_d = (int64_t)(anchor_side_px * 90) / 100;
    return dist2 >= min_d * min_d && dist2 <= max_d * max_d;
}

/* Combined candidate reranking score (Q9) for Top-K body/head ROI selection. */
static inline int32_t pet_candidate_score_q9(int32_t eye_l_q9, int32_t eye_r_q9,
                                             int32_t head_score_q9, int geom_ok)
{
    int32_t mean_eye_q9 = (eye_l_q9 + eye_r_q9) >> 1;
    int32_t h_term = (head_score_q9 * PET_RERANK_HEAD_WEIGHT_Q8) >> 8;
    return mean_eye_q9 + h_term - (geom_ok ? 0 : PET_RERANK_GEOM_PENALTY);
}

/* Dual-threshold decision: 0 = no detection, 1 = display box only, 2 = confirm eye-AF lock. */
static inline int pet_decide_state(int32_t head_score_q9, int32_t combined_eye_score_q9,
                                   int geom_ok, int32_t eye_lock_gate_q9)
{
    if (head_score_q9 < PET_HEAD_DISPLAY_GATE_Q9) return 0;
    if (geom_ok && combined_eye_score_q9 >= eye_lock_gate_q9) return 2;
    return 1;
}

#endif
