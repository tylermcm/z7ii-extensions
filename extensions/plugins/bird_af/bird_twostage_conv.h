/* SPDX-License-Identifier: MIT */
#ifndef Z72_BIRD_TWOSTAGE_CONV_H
#define Z72_BIRD_TWOSTAGE_CONV_H

#include <stdint.h>
#include "bird_dot4.h"

struct bird_ts_layer {
    const int16_t *weights;
    const int32_t *bias;
    unsigned in, out, kernel, stride, depthwise, weight_shift;
};

static inline int bird_ts_clamp(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static inline int16_t bird_ts_act(int value, int relu)
{
#if defined(__arm__)
    if (relu) __asm__("usat %0, #13, %1" : "=r"(value) : "r"(value) : "cc");
    else __asm__("ssat %0, #14, %1" : "=r"(value) : "r"(value) : "cc");
    return (int16_t)value;
#else
    return (int16_t)bird_ts_clamp(value, relu ? 0 : -8192, 8191);
#endif
}

static inline void bird_ts_conv_pw(const int16_t *src, int16_t *dst, unsigned width, unsigned height,
                                    const struct bird_ts_layer *layer, int relu)
{
    unsigned in = layer->in, out = layer->out, shift = layer->weight_shift;
    unsigned groups = in >> 2u;
    int round = 1 << (shift - 1u);
    unsigned npix = width * height;
    for (unsigned i = 0; i < npix; ++i) {
        const int16_t *pixel = src + i * in;
        int16_t *output = dst + i * out;
        for (unsigned c = 0; c < out; c += 4u) {
            const int32_t *bias = layer->bias + c;
            int sums[4] = {bias[0], bias[1], bias[2], bias[3]};
            bird_dot4(pixel, layer->weights + c * in, groups, sums);
            output[c]      = bird_ts_act((sums[0] + round) >> shift, relu);
            output[c + 1u] = bird_ts_act((sums[1] + round) >> shift, relu);
            output[c + 2u] = bird_ts_act((sums[2] + round) >> shift, relu);
            output[c + 3u] = bird_ts_act((sums[3] + round) >> shift, relu);
        }
    }
}

/* L1D-cache-tiled pointwise 1x1 conv for heavy P6 layers (reuses each weight block across all pixels). */
static inline void bird_ts_conv_pw_tiled(const int16_t *src, int16_t *dst, unsigned width, unsigned height,
                                          const struct bird_ts_layer *layer, int relu)
{
    unsigned in = layer->in, out = layer->out, shift = layer->weight_shift;
    unsigned groups = in >> 2u;
    int round = 1 << (shift - 1u);
    unsigned npix = width * height;
    for (unsigned c = 0; c < out; c += 4u) {
        const int16_t *w_block = layer->weights + c * in;
        const int32_t b0 = layer->bias[c];
        const int32_t b1 = layer->bias[c + 1u];
        const int32_t b2 = layer->bias[c + 2u];
        const int32_t b3 = layer->bias[c + 3u];
        for (unsigned i = 0; i < npix; ++i) {
            const int16_t *pixel = src + i * in;
            int16_t *output = dst + i * out + c;
            int sums[4] = {b0, b1, b2, b3};
            bird_dot4(pixel, w_block, groups, sums);
            output[0] = bird_ts_act((sums[0] + round) >> shift, relu);
            output[1] = bird_ts_act((sums[1] + round) >> shift, relu);
            output[2] = bird_ts_act((sums[2] + round) >> shift, relu);
            output[3] = bird_ts_act((sums[3] + round) >> shift, relu);
        }
    }
}

static inline void bird_ts_dw_border_px(const int16_t *src, int16_t *output, unsigned width, unsigned height,
                                     unsigned sy, unsigned sx, unsigned in, unsigned shift, int round,
                                     const int16_t *weights, const int32_t *bias, const int16_t *zero)
{
    const int16_t *p[9];
    for (int dy = -1; dy <= 1; ++dy) {
        unsigned yy = sy + (unsigned)dy;
        const int16_t *row = (yy < height) ? src + yy * width * in : (const int16_t *)0;
        for (int dx = -1; dx <= 1; ++dx) {
            unsigned xx = sx + (unsigned)dx;
            p[3 * (dy + 1) + (dx + 1)] = (row && xx < width) ? row + xx * in : zero;
        }
    }
#if defined(__arm__)
    for (unsigned c = 0; c < in; c += 2u) {
        int lo = bias[c], hi = bias[c + 1u];
        const int16_t *w = weights + c;
        for (unsigned tap = 0; tap < 9u; ++tap) {
            bird_word a = *(const bird_word *)(p[tap] + c);
            bird_word b = *(const bird_word *)(w + tap * in);
            __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
        }
        output[c]      = bird_ts_act((lo + round) >> shift, 1);
        output[c + 1u] = bird_ts_act((hi + round) >> shift, 1);
    }
#else
    for (unsigned c = 0; c < in; ++c) {
        int sum = bias[c];
        for (unsigned tap = 0; tap < 9u; ++tap) sum += p[tap][c] * weights[tap * in + c];
        output[c] = bird_ts_act((sum + round) >> shift, 1);
    }
#endif
}

/* 3x3 depthwise conv (even channels <= 48, stride 1 or 2, ReLU=1).
 * Pre-increment interior sliding window avoids past-the-end pointer UB and Thumb-2 register spills. */
static inline void bird_ts_conv_dw_rows(const int16_t *src, int16_t *dst, unsigned width, unsigned height,
                                         const struct bird_ts_layer *layer, unsigned first, unsigned end)
{
    static _Alignas(4) const int16_t zero[48] = {0};
    unsigned in = layer->in, step = layer->stride, shift = layer->weight_shift;
    unsigned ow = width >> (step - 1u);
    int round = 1 << (shift - 1u);
    const int16_t *weights = layer->weights;
    const int32_t *bias = layer->bias;
    unsigned row_s = width * in;

    for (unsigned y = first; y < end; ++y) {
        unsigned sy = y * step;
        int16_t *dst_row = dst + y * ow * in;
        if (sy == 0u || sy + 1u >= height) {
            for (unsigned x = 0; x < ow; ++x)
                bird_ts_dw_border_px(src, dst_row + x * in, width, height, sy, x * step, in, shift, round, weights, bias, zero);
            continue;
        }
        bird_ts_dw_border_px(src, dst_row, width, height, sy, 0u, in, shift, round, weights, bias, zero);
        unsigned x_end = (step == 1u) ? (ow > 1u ? ow - 1u : 1u) : ((ow * 2u - 1u < width) ? ow : (ow > 1u ? ow - 1u : 1u));
        const int16_t *r0_base = src + (sy - 1u) * row_s;
#if defined(__arm__)
        if (step == 1u && x_end > 1u) {
            for (unsigned c = 0; c < in; c += 2u) {
                int b0 = bias[c] + round, b1 = bias[c + 1u] + round;
                bird_word wc[9];
                const int16_t *wp = weights + c;
                for (unsigned t = 0; t < 9u; ++t) wc[t] = *(const bird_word *)(wp + t * in);
                const int16_t *p0 = r0_base + in + c;
                const int16_t *p1 = p0 + row_s;
                const int16_t *p2 = p1 + row_s;
                bird_word a00 = *(const bird_word *)(p0 - in), a01 = *(const bird_word *)p0;
                bird_word a10 = *(const bird_word *)(p1 - in), a11 = *(const bird_word *)p1;
                bird_word a20 = *(const bird_word *)(p2 - in), a21 = *(const bird_word *)p2;
                int16_t *out = dst_row + c;
                for (unsigned x = 1u; x < x_end; ++x) {
                    p0 += in; p1 += in; p2 += in; out += in;
                    int lo = b0, hi = b1;
                    bird_word a02 = *(const bird_word *)p0;
                    bird_word a12 = *(const bird_word *)p1;
                    bird_word a22 = *(const bird_word *)p2;
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a00), "r"(wc[0]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a01), "r"(wc[1]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a02), "r"(wc[2]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a10), "r"(wc[3]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a11), "r"(wc[4]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a12), "r"(wc[5]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a20), "r"(wc[6]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a21), "r"(wc[7]));
                    __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a22), "r"(wc[8]));
                    lo >>= shift; hi >>= shift;
                    bird_word packed;
                    __asm__("usat %0, #13, %0\n\tusat %1, #13, %1\n\tpkhbt %2, %0, %1, lsl #16"
                            : "+r"(lo), "+r"(hi), "=r"(packed) : : "cc");
                    *(bird_word *)out = packed;
                    a00 = a01; a01 = a02;
                    a10 = a11; a11 = a12;
                    a20 = a21; a21 = a22;
                }
            }
        } else
#endif
        {
            for (unsigned x = 1u; x < x_end; ++x) {
                unsigned off = (x * step) * in;
                const int16_t *r0 = r0_base + off;
                const int16_t *r1 = r0 + row_s;
                const int16_t *r2 = r1 + row_s;
                int16_t *out = dst_row + x * in;
#if defined(__arm__)
                for (unsigned c = 0; c < in; c += 2u) {
                    int lo = bias[c] + round, hi = bias[c + 1u] + round;
                    const int16_t *wc = weights + c;
                    bird_word a, b;
                    a = *(const bird_word *)(r0 - in + c); b = *(const bird_word *)(wc);          __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r0      + c); b = *(const bird_word *)(wc + in);     __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r0 + in + c); b = *(const bird_word *)(wc + 2u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r1 - in + c); b = *(const bird_word *)(wc + 3u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r1      + c); b = *(const bird_word *)(wc + 4u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r1 + in + c); b = *(const bird_word *)(wc + 5u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r2 - in + c); b = *(const bird_word *)(wc + 6u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r2      + c); b = *(const bird_word *)(wc + 7u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    a = *(const bird_word *)(r2 + in + c); b = *(const bird_word *)(wc + 8u*in);  __asm__("smlabb %0, %2, %3, %0\n\tsmlatt %1, %2, %3, %1" : "+&r"(lo), "+&r"(hi) : "r"(a), "r"(b));
                    lo >>= shift; hi >>= shift;
                    bird_word packed;
                    __asm__("usat %0, #13, %0\n\tusat %1, #13, %1\n\tpkhbt %2, %0, %1, lsl #16"
                            : "+r"(lo), "+r"(hi), "=r"(packed) : : "cc");
                    *(bird_word *)(out + c) = packed;
                }
#else
                const int16_t *r0l = r0 - in, *r0r = r0 + in;
                const int16_t *r1l = r1 - in, *r1r = r1 + in;
                const int16_t *r2l = r2 - in, *r2r = r2 + in;
                for (unsigned c = 0; c < in; ++c) {
                    const int16_t *wc = weights + c;
                    int sum = bias[c]
                        + r0l[c]*wc[0]     + r0[c]*wc[in]     + r0r[c]*wc[2u*in]
                        + r1l[c]*wc[3u*in] + r1[c]*wc[4u*in]  + r1r[c]*wc[5u*in]
                        + r2l[c]*wc[6u*in] + r2[c]*wc[7u*in]  + r2r[c]*wc[8u*in];
                    out[c] = bird_ts_act((sum + round) >> shift, 1);
                }
#endif
            }
        }
        for (unsigned x = x_end; x < ow; ++x)
            bird_ts_dw_border_px(src, dst_row + x * in, width, height, sy, x * step, in, shift, round, weights, bias, zero);
    }
}

static inline void bird_ts_conv_dw(const int16_t *src, int16_t *dst, unsigned width, unsigned height,
                                    const struct bird_ts_layer *layer)
{
    bird_ts_conv_dw_rows(src, dst, width, height, layer, 0, height >> (layer->stride - 1u));
}

static inline void bird_ts_add_sat(int16_t *dst, const int16_t *src, unsigned n_elems)
{
#if defined(__arm__)
    for (unsigned i = 0; i < n_elems; i += 2u) {
        bird_word a = *(const bird_word *)(src + i);
        bird_word b = *(const bird_word *)(dst + i);
        __asm__("uadd16 %0, %0, %1\n\tusat16 %0, #13, %0" : "+r"(b) : "r"(a) : "cc");
        *(bird_word *)(dst + i) = b;
    }
#else
    for (unsigned i = 0; i < n_elems; ++i)
        dst[i] = bird_ts_act((int)dst[i] + (int)src[i], 1);
#endif
}

static inline void bird_ts_upadd_sat(int16_t *dst, const int16_t *src, unsigned w, unsigned h, unsigned c)
{
    unsigned sw = w >> 1u;
    for (unsigned y = 0; y < h; ++y) {
        unsigned sy = y >> 1u;
        for (unsigned x = 0; x < w; ++x) {
            const int16_t *p = src + (sy * sw + (x >> 1u)) * c;
            int16_t *q = dst + (y * w + x) * c;
#if defined(__arm__)
            for (unsigned ch = 0; ch < c; ch += 2u) {
                bird_word a = *(const bird_word *)(p + ch);
                bird_word b = *(const bird_word *)(q + ch);
                __asm__("uadd16 %0, %0, %1\n\tusat16 %0, #13, %0" : "+r"(b) : "r"(a) : "cc");
                *(bird_word *)(q + ch) = b;
            }
#else
            for (unsigned ch = 0; ch < c; ++ch)
                q[ch] = bird_ts_act((int)q[ch] + (int)p[ch], 1);
#endif
        }
    }
}

#endif /* Z72_BIRD_TWOSTAGE_CONV_H */
