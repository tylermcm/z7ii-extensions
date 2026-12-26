/* SPDX-License-Identifier: MIT */
/* Unified Gen3 Cat/Dog specialist Pet AF cascade inside the single pet_af slave plugin:
 *   Stage 1: body_v4_felid_kd (8,036 params, 5ch, ap10k_felid 0.6000, oxford 0.7073)
 *   Stage 2 (Mode 1 Cat): head_cat_s8_w16_kd (17,544 params, 8ch S8, CatFLW 0.6263, TEST 0.4356)
 *   Stage 2 (Mode 2 Dog): head_dog_s8_w16_v2 (17,544 params, 8ch S8, DogFLW 0.6326, gap +5.17 pp)
 *   Stage 3: gated eye_w36b8_cat / eye_w36b8_dog (14,402 params, pet_fast_conv accelerated)
 *
 * Incorporates PR #45 optimizations:
 *   - super_ws disjoint-lifetime union BSS (179,712 B, saving 112,128 B vs naive)
 *   - division-free LUT ROI crop (0 integer divisions/frame, bit-exact)
 *   - pixel-level 8ch S8 input (ARMv7-A usada8/usub8/sel SIMD, 0 memcpy into hw_in)
 *   - pet_fast_conv.h (L1D tiled PW + zero[72] packed smlabb/usat13/pkhbt DW)
 */
#include "subject_af_types.h"
#include "subject_af_peer.h"
#define Z72_AF_FULL_FRAME
#include "../bird_af/bird_fixed_infer.h"
#include "body_v4_felid_kd_weights.h"
#include "head_cat_s8_w16_kd_weights.h"
#include "head_dog_s8_w16_v2_weights.h"
#include "eye_w36b8_cat_weights.h"
#include "eye_w36b8_dog_weights.h"
#include "pet_af_cascade_v2.h"
#include "pet_fast_conv.h"

enum {
    PET_BODY_DISPLAY_GATE_Q9 = -760,
    PET_HEAD_DISPLAY_CAT_Q9  = -900, /* Gen3: peak cat sweet spot (matches Z72DG013, unlocks tiny kittens) */
    PET_HEAD_DISPLAY_DOG_Q9  = -740, /* Gen3: locked dog winner from Z72DG022 (144/144 valid, 3 eye locks) */
    PET_EYE_STAGE_GATE_Q9    = -800, /* Gen3: relaxed to feed Stage 3 eye on -900 cats & -740 dogs */
    PET_EYE_LOCK_TEST_Q9     =  200, /* Proven real-camera Eye-AF lock threshold */
    PET_EYE_CH               =   36,
    PET_EYE_BLOCKS           =    8,
    PET_EYE_SIZE             =   32,
};

/* Disjoint-lifetime super union BSS (179,712 B vs naive 291,840 B -> saves 112,128 B!). */
static _Alignas(4) union {
    struct {
        union {
            uint8_t roi_frame[BIRD_FRAME_W * BIRD_FRAME_H]; /* 98,304 B */
            struct {
                int16_t fine_a[BIRD_BODY_CELLS * 16];       /* 49,152 B */
                int16_t fine_b[BIRD_BODY_CELLS * 16];       /* 49,152 B */
            } f;
        } roi_or_fine;
        int16_t mid_a[BIRD_MID_CELLS * 28];                 /* 21,504 B */
        int16_t mid_b[BIRD_MID_CELLS * 28];                 /* 21,504 B */
        union {
            int16_t hw_in[BIRD_BODY_CELLS * 8];             /* 24,576 B */
            int16_t deep_a[BIRD_DEEP_CELLS * 72];           /* 13,824 B */
        } deep_or_in;
        int16_t deep_b[BIRD_DEEP_CELLS * 72];               /* 13,824 B */
    } s2;
    struct {
        uint8_t eye_crop[PET_EYE_SIZE * PET_EYE_SIZE];      /*  1,024 B */
        int16_t eye_buf0[PET_EYE_GRID * PET_EYE_GRID * PET_EYE_CH]; /* 18,432 B */
        int16_t eye_buf1[PET_EYE_GRID * PET_EYE_GRID * PET_EYE_CH]; /* 18,432 B */
    } s3;
} super_ws;

static int bird_fixed_parallel(const int16_t *src, int16_t *dst, unsigned width, unsigned height,
                               const struct bird_fixed_layer *layer, int relu)
{
    (void)src; (void)dst; (void)width; (void)height; (void)layer; (void)relu;
    return 0;
}

static unsigned pet_offset(int logit)
{
    static const int16_t thresholds[] = {-1386, -750, -403, -128, 129, 404, 751, 1387};
    unsigned pixel = 0;
    while (pixel < 8u && logit >= thresholds[pixel]) ++pixel;
    return pixel;
}

static void pet_report_work(int32_t body_q9, int32_t head_q9, int32_t eye_l_q9, int32_t eye_r_q9,
                            int body_pass, int head_pass, int eye_ran, int eye_lock,
                            int geom_ok, unsigned state, unsigned cx, unsigned cy)
{
#ifdef Z72_BIRD_S4
    struct z72_subject_af_work work = {
        .tag = Z72_PET_WORK_TAG,
        .rows = ((uint32_t)(uint16_t)(int16_t)body_q9) |
                (((uint32_t)(uint16_t)(int16_t)head_q9) << 16),
        .assisted = ((uint32_t)(uint16_t)(int16_t)eye_l_q9) |
                    (((uint32_t)(uint16_t)(int16_t)eye_r_q9) << 16),
        .core_mask = (body_pass ? 1u : 0u) |
                     (head_pass ? 2u : 0u) |
                     (eye_ran ? 4u : 0u) |
                     (eye_lock ? 8u : 0u) |
                     ((geom_ok ? 1u : 0u) << 4) |
                     ((state & 3u) << 5),
        .target = ((uint32_t)(cx & 0xffffu)) | (((uint32_t)(cy & 0xffffu)) << 16),
    };
    z72_subject_af_report_work(&work);
#else
    (void)body_q9; (void)head_q9; (void)eye_l_q9; (void)eye_r_q9;
    (void)body_pass; (void)head_pass; (void)eye_ran; (void)eye_lock;
    (void)geom_ok; (void)state; (void)cx; (void)cy;
#endif
}

/* Division-free LUT ROI crop/resize (PR #45 pattern): bit-exact to (x * rw) / W with 0 divisions. */
static void pet_crop_resize_roi(const unsigned char *src, unsigned rx0, unsigned ry0,
                                unsigned rx1, unsigned ry1, unsigned char *dst)
{
    unsigned rw = rx1 > rx0 ? rx1 - rx0 : 1u;
    unsigned rh = ry1 > ry0 ? ry1 - ry0 : 1u;
    if (rw > BIRD_FRAME_W) rw = BIRD_FRAME_W;
    if (rh > BIRD_FRAME_H) rh = BIRD_FRAME_H;
    uint16_t xs[BIRD_FRAME_W];
    uint16_t ys[BIRD_FRAME_H];
    unsigned q = 0u, acc = 0u;
    for (unsigned x = 0u; x < BIRD_FRAME_W; ++x) {
        unsigned sx = rx0 + q;
        if (sx >= BIRD_FRAME_W) sx = BIRD_FRAME_W - 1u;
        xs[x] = (uint16_t)sx;
        acc += rw;
        if (acc >= BIRD_FRAME_W) { acc -= BIRD_FRAME_W; ++q; }
    }
    q = 0u; acc = 0u;
    for (unsigned y = 0u; y < BIRD_FRAME_H; ++y) {
        unsigned sy = ry0 + q;
        if (sy >= BIRD_FRAME_H) sy = BIRD_FRAME_H - 1u;
        ys[y] = (uint16_t)sy;
        acc += rh;
        if (acc >= BIRD_FRAME_H) { acc -= BIRD_FRAME_H; ++q; }
    }
    for (unsigned y = 0u; y < BIRD_FRAME_H; ++y) {
        const unsigned char *srow = src + (unsigned)ys[y] * BIRD_FRAME_W;
        unsigned char *drow = dst + y * BIRD_FRAME_W;
        for (unsigned x = 0u; x < BIRD_FRAME_W; ++x)
            drow[x] = srow[xs[x]];
    }
}

static void pet_upadd_fast(int16_t *dest, const int16_t *src, unsigned w, unsigned h, unsigned ch)
{
    for (unsigned y = 0u; y < h; ++y) for (unsigned x = 0u; x < w; ++x) {
        const int16_t *p = src + ((y / 2u) * (w / 2u) + (x / 2u)) * ch;
        int16_t *q = dest + (y * w + x) * ch;
        for (unsigned c = 0u; c < ch; ++c) q[c] = pet_fast_act(q[c] + p[c], 1);
    }
}

/* Stage 2 WideHeadStudent (8ch S8, 17,544 params) running inside super_ws with zero memcpy. */
static void pet_head_s8_w16_forward(const uint8_t *frame_256x384, const struct bird_fixed_layer *layers)
{
    pet_s8_input(frame_256x384, super_ws.s2.deep_or_in.hw_in);

    int16_t *fine_a = super_ws.s2.roi_or_fine.f.fine_a;
    int16_t *fine_b = super_ws.s2.roi_or_fine.f.fine_b;
    int16_t *mid_a  = super_ws.s2.mid_a;
    int16_t *mid_b  = super_ws.s2.mid_b;
    int16_t *deep_a = super_ws.s2.deep_or_in.deep_a;
    int16_t *deep_b = super_ws.s2.deep_b;

    pet_fast_conv(super_ws.s2.deep_or_in.hw_in, fine_a, BIRD_BODY_W, BIRD_BODY_H, layers + 0, 1);
    pet_fast_conv(fine_a, fine_b, BIRD_BODY_W, BIRD_BODY_H, layers + 1, 1);
    pet_fast_conv(fine_b, fine_a, BIRD_BODY_W, BIRD_BODY_H, layers + 2, 1);
    pet_fast_conv(fine_a, mid_a,  BIRD_BODY_W, BIRD_BODY_H, layers + 3, 1);
    pet_fast_conv(mid_a,  mid_b,  BIRD_BODY_W / 2u, BIRD_BODY_H / 2u, layers + 4, 1);
    pet_fast_conv(mid_b,  mid_a,  BIRD_BODY_W / 2u, BIRD_BODY_H / 2u, layers + 5, 1);
    pet_fast_conv(mid_a,  deep_a, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 6, 1);
    pet_fast_conv(deep_a, deep_b, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 7, 1);
    pet_fast_conv(deep_b, deep_a, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 8, 1);
    pet_fast_conv(deep_a, deep_b, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 9, 1);
    pet_fast_conv(deep_b, deep_a, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 10, 1);
    pet_fast_conv(deep_a, deep_b, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 11, 1);
    pet_fast_conv(deep_b, deep_a, BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 12, 1);
    pet_fast_conv(deep_a, mid_a,  BIRD_BODY_W / 4u, BIRD_BODY_H / 4u, layers + 13, 1);
    pet_upadd_fast(mid_b, mid_a, BIRD_BODY_W / 2u, BIRD_BODY_H / 2u, 28u);
    pet_fast_conv(mid_b, mid_a, BIRD_BODY_W / 2u, BIRD_BODY_H / 2u, layers + 14, 1);
    pet_upadd_fast(fine_a, mid_a, BIRD_BODY_W, BIRD_BODY_H, 16u);
    pet_fast_conv(fine_a, bird_cascade_output, BIRD_BODY_W, BIRD_BODY_H, layers + 15, 0);
}

static void pet_axis(int center, int side, int extent, int out[PET_EYE_SIZE])
{
    int left = center - side / 2;
    if (left < 0) left = 0;
    if (left > extent - side) left = extent - side;
    for (int i = 0; i < PET_EYE_SIZE; ++i)
        out[i] = left + (((2 * i + 1) * side) >> 6);
}

static void pet_eye_forward(const unsigned char *pixels, const struct bird_fixed_layer *layers,
                            int16_t out[2 * PET_EYE_GRID * PET_EYE_GRID])
{
    for (unsigned y = 0; y < PET_EYE_GRID; ++y) for (unsigned x = 0; x < PET_EYE_GRID; ++x) {
        int16_t *v = super_ws.s3.eye_buf0 + (y * PET_EYE_GRID + x) * 4;
        const unsigned char *p = pixels + (2 * y) * PET_EYE_SIZE + 2 * x;
        v[0] = (int)p[0] * 4 - 512;
        v[1] = (int)p[1] * 4 - 512;
        v[2] = (int)p[PET_EYE_SIZE] * 4 - 512;
        v[3] = (int)p[PET_EYE_SIZE + 1] * 4 - 512;
    }
    pet_fast_conv(super_ws.s3.eye_buf0, super_ws.s3.eye_buf1, PET_EYE_GRID, PET_EYE_GRID, layers, 1);
    for (unsigned layer = 1; layer < 1 + 2 * PET_EYE_BLOCKS; layer += 2) {
        pet_fast_conv(super_ws.s3.eye_buf1, super_ws.s3.eye_buf0, PET_EYE_GRID, PET_EYE_GRID, layers + layer, 1);
        pet_fast_conv(super_ws.s3.eye_buf0, super_ws.s3.eye_buf1, PET_EYE_GRID, PET_EYE_GRID, layers + layer + 1, 1);
    }
    pet_fast_conv(super_ws.s3.eye_buf1, bird_cascade_output, PET_EYE_GRID, PET_EYE_GRID,
                  layers + 1 + 2 * PET_EYE_BLOCKS, 0);
    for (unsigned i = 0; i < 2 * PET_EYE_GRID * PET_EYE_GRID; ++i)
        out[i] = bird_cascade_output[i];
}

int z72_pet_af_infer(const unsigned char *image, const struct z72_subject_af_roi *roi,
                     struct z72_subject_af_hit *hit)
{

    uint32_t species = 1u; /* Default to Cat specialist if unset */
#ifdef Z72_BIRD_S4
    const struct z72_subject_af_peer_request *req = z72_subject_af_request();
    if (req && req->source_tick == 2u) species = 2u;
#endif
    const struct bird_fixed_layer *head_layers = (species == 2u) ? pet_head_dog16_layers : pet_head_cat16_layers;
    const struct bird_fixed_layer *eye_layers  = (species == 2u) ? pet_eye_dog_layers    : pet_eye_cat_layers;

    /* Stage 1: body_v4_felid_kd on full 384x256 frame */
    bird_cascade_input(image, 0, 0, 1, BIRD_BODY_W, BIRD_BODY_H, 8);
    bird_cascade_forward(BIRD_BODY_W, BIRD_BODY_H, pet_body_layers);
    int body_best = -32768;
    unsigned bx = BIRD_FRAME_W / 2u, by = BIRD_FRAME_H / 2u, bw = BIRD_FRAME_W, bh = BIRD_FRAME_H;
    for (unsigned y = 0; y < BIRD_BODY_H; ++y) for (unsigned x = 0; x < BIRD_BODY_W; ++x) {
        const int16_t *v = bird_cascade_output + 8 * (y * BIRD_BODY_W + x);
        if (v[0] <= body_best) continue;
        unsigned px = bird_fixed_clamp(8 * x + pet_offset(v[1]), 0, BIRD_FRAME_W - 1);
        unsigned py = bird_fixed_clamp(8 * y + pet_offset(v[2]), 0, BIRD_FRAME_H - 1);
        if (!z72_subject_af_contains(roi, px, py)) continue;
        body_best = v[0];
        bx = px; by = py;
        bw = bird_cascade_extent(v[3]);
        bh = bird_cascade_extent(v[4]);
    }

    int body_pass = 0;
    unsigned rx0 = 0, ry0 = 0, rx1 = BIRD_FRAME_W, ry1 = BIRD_FRAME_H;
    if (body_best >= PET_BODY_DISPLAY_GATE_Q9 && bw >= 16u && bh >= 16u) {
        body_pass = 1;
        /* 28% body ROI margin + 3:2 aspect-preserving crop. */
        int exp_w = (int)(bw * 156u / 100u);
        int exp_h = (int)(bh * 156u / 100u);
        if (exp_w * BIRD_FRAME_H < exp_h * BIRD_FRAME_W)
            exp_w = (exp_h * BIRD_FRAME_W + BIRD_FRAME_H - 1) / BIRD_FRAME_H;
        else
            exp_h = (exp_w * BIRD_FRAME_H + BIRD_FRAME_W - 1) / BIRD_FRAME_W;
        if (exp_w > BIRD_FRAME_W || exp_h > BIRD_FRAME_H) { exp_w = BIRD_FRAME_W; exp_h = BIRD_FRAME_H; }
        int x0 = (int)bx - exp_w / 2;
        int y0 = (int)by - exp_h / 2;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x0 + exp_w > BIRD_FRAME_W) x0 = BIRD_FRAME_W - exp_w;
        if (y0 + exp_h > BIRD_FRAME_H) y0 = BIRD_FRAME_H - exp_h;
        rx0 = (unsigned)x0;
        ry0 = (unsigned)y0;
        rx1 = (unsigned)(x0 + exp_w);
        ry1 = (unsigned)(y0 + exp_h);
    }

    /* Stage 2: species-specialized 17.5k 8ch S8 head detector on zoomed 384x256 ROI */
    const unsigned char *head_src = image;
    if (rx0 > 0 || ry0 > 0 || rx1 < BIRD_FRAME_W || ry1 < BIRD_FRAME_H) {
        pet_crop_resize_roi(image, rx0, ry0, rx1, ry1, super_ws.s2.roi_or_fine.roi_frame);
        head_src = super_ws.s2.roi_or_fine.roi_frame;
    }
    pet_head_s8_w16_forward(head_src, head_layers);

    int head_best = -32768;
    unsigned hx = 0, hy = 0, hw = 0, hh = 0;
    unsigned rw = rx1 - rx0, rh = ry1 - ry0;
    for (unsigned y = 0; y < BIRD_BODY_H; ++y) for (unsigned x = 0; x < BIRD_BODY_W; ++x) {
        const int16_t *v = bird_cascade_output + 8 * (y * BIRD_BODY_W + x);
        if (v[0] <= head_best) continue;
        unsigned lx = bird_fixed_clamp(8 * x + pet_offset(v[1]), 0, BIRD_FRAME_W - 1);
        unsigned ly = bird_fixed_clamp(8 * y + pet_offset(v[2]), 0, BIRD_FRAME_H - 1);
        unsigned fx = rx0 + (lx * rw) / BIRD_FRAME_W;
        unsigned fy = ry0 + (ly * rh) / BIRD_FRAME_H;
        if (!z72_subject_af_contains(roi, fx, fy)) continue;
        head_best = v[0];
        hx = fx; hy = fy;
        hw = (bird_cascade_extent(v[3]) * rw) / BIRD_FRAME_W;
        hh = (bird_cascade_extent(v[4]) * rh) / BIRD_FRAME_H;
    }
    int head_gate = (species == 2u) ? PET_HEAD_DISPLAY_DOG_Q9 : PET_HEAD_DISPLAY_CAT_Q9;
    if (head_best < head_gate || hw < 4u || hh < 4u || hw >= BIRD_FRAME_W || hh >= BIRD_FRAME_H) {
        pet_report_work(body_best, head_best, -32768, -32768, body_pass, 0, 0, 0, 0, 0u, hx, hy);
        return 0;
    }

    /* Stage 3: species-specialized eye_w36b8 (14,402 params) on 32x32 head crop */
    unsigned out_x = hx, out_y = hy, out_w = hw, out_h = hh;
    int eye_ran = 0, eye_lock = 0, geom_ok = 0;
    int32_t eye_l_q9 = -32768, eye_r_q9 = -32768;
    uint8_t state = 1;
    if (head_best >= PET_EYE_STAGE_GATE_Q9) {
        eye_ran = 1;
        int side = bird_fixed_clamp((int)(hw > hh ? hw : hh), 20, 240);
        int xs[PET_EYE_SIZE], ys[PET_EYE_SIZE];
        pet_axis((int)hx, side, BIRD_FRAME_W, xs);
        pet_axis((int)hy, side, BIRD_FRAME_H, ys);
        for (int r = 0; r < PET_EYE_SIZE; ++r) {
            const unsigned char *srow = image + ys[r] * BIRD_FRAME_W;
            for (int c = 0; c < PET_EYE_SIZE; ++c)
                super_ws.s3.eye_crop[r * PET_EYE_SIZE + c] = srow[xs[c]];
        }
        int16_t eye_maps[2 * PET_EYE_GRID * PET_EYE_GRID];
        pet_eye_forward(super_ws.s3.eye_crop, eye_layers, eye_maps);
        struct pet_eye_decode el = pet_eye_decode_subpixel(eye_maps);
        struct pet_eye_decode er = pet_eye_decode_subpixel(eye_maps + PET_EYE_GRID * PET_EYE_GRID);
        eye_l_q9 = el.peak_q9;
        eye_r_q9 = er.peak_q9;

        int32_t lx_px = xs[1] + ((el.cell_x_q8 * (xs[PET_EYE_SIZE - 1] - xs[1])) / (15 * 256));
        int32_t ly_px = ys[1] + ((el.cell_y_q8 * (ys[PET_EYE_SIZE - 1] - ys[1])) / (15 * 256));
        int32_t rx_px = xs[1] + ((er.cell_x_q8 * (xs[PET_EYE_SIZE - 1] - xs[1])) / (15 * 256));
        int32_t ry_px = ys[1] + ((er.cell_y_q8 * (ys[PET_EYE_SIZE - 1] - ys[1])) / (15 * 256));
        geom_ok = pet_eye_geometry_ok(lx_px, ly_px, rx_px, ry_px, side);
        int32_t mean_eye_q9 = (eye_l_q9 + eye_r_q9) >> 1;


        if (geom_ok && mean_eye_q9 >= PET_EYE_LOCK_TEST_Q9) {
            eye_lock = 1;
            out_x = (unsigned)bird_fixed_clamp((lx_px + rx_px) >> 1, 0, BIRD_FRAME_W - 1);
            out_y = (unsigned)bird_fixed_clamp((ly_px + ry_px) >> 1, 0, BIRD_FRAME_H - 1);
            state = 2;
        }
    }
    pet_report_work(body_best, head_best, eye_l_q9, eye_r_q9,
                    body_pass, 1, eye_ran, eye_lock, geom_ok, state, out_x, out_y);

    *hit = (struct z72_subject_af_hit){
        z72_subject_af_fraction(out_x, BIRD_FRAME_W), z72_subject_af_fraction(out_y, BIRD_FRAME_H),
        z72_subject_af_fraction(out_w, BIRD_FRAME_W), z72_subject_af_fraction(out_h, BIRD_FRAME_H)
    };
    return 1;
}
