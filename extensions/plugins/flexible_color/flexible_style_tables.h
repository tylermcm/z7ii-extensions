/* SPDX-License-Identifier: MIT */
#ifndef Z72_FLEXIBLE_STYLE_TABLES_H
#define Z72_FLEXIBLE_STYLE_TABLES_H

#include <stddef.h>
#include <stdint.h>

/* Fixed, learned corrections, not a copy of the native calibration tables.
 * RGB knots are at min(32*i,4095), on the native RGB-curve output domain.
 * CPXS rows are A/B/C/D/E/F; the same delta is added to both native banks.
 */
struct z72_style_fixed {
    uint16_t rgb[3][129];
    int16_t cpxs_delta[6][32];
};

#define Z72_STYLE_RGB_BYTES 132u
#define Z72_STYLE_CPXS_BYTES 64u
#define Z72_STYLE_RGB_MASK 0x3fu
#define Z72_STYLE_CPXS_MASK 0xfffu

enum z72_style_chroma_mode {
    Z72_STYLE_CHROMA_NORMAL,
    Z72_STYLE_CHROMA_NONE,
    Z72_STYLE_CHROMA_LUMA_ONLY,
    Z72_STYLE_LUT_BASE,
    Z72_STYLE_LUT_PREVIEW,
    Z72_STYLE_LUT_NATIVE_PREVIEW,
};

/* One instance per physical target, held under the caller's publication lock.
 * Originals are copied from native input, never from generated output. They
 * represent the sequence of successfully published native delta requests.
 */
struct z72_style_state {
    uint32_t rgb_valid, cpxs_valid, rgb_modified, cpxs_modified;
    uint32_t rgb_mode, matrix_valid; /* 0 unknown,1 alternating65,2 split129 */
    uint8_t rgb_kind[6]; /* 0 unknown,1 full65,2 first66,3 final63 */
    uint8_t matrix[176];
    _Alignas(4) uint16_t rgb[6][66];
    _Alignas(4) int16_t cpxs[12][32];
    uint32_t tone_valid, tone_modified;
    _Alignas(4) uint16_t tone[4][258];
};

struct z72_style_transaction {
    struct z72_style_state next;
    uint32_t root[53], rgb_pointers[6], cpxs_pointers[22];
    uint16_t rgb[6][66];
    int16_t cpxs[12][32];
    uint32_t tone_pointers[4];
    _Alignas(4) uint16_t tone_y[258], tone_uv[258];
    uint32_t applied, restored, deferred;
};

static inline int z72_style_ram(uintptr_t address, size_t size)
{
#ifdef Z72_STYLE_ON_SLAVE
    const uintptr_t start=0xc1000000u,end=0xc8200000u;
#else
    const uintptr_t start=0xb0000000u,end=0xc0000000u;
#endif
    return !(address & 3u) && address >= start && address < end && size <= end-address;
}

static inline void z72_style_copy(void *destination, const void *source, size_t size)
{
    volatile uint8_t *out = (volatile uint8_t *)destination;
    const volatile uint8_t *in = (const volatile uint8_t *)source;
    if (!(((uintptr_t)out | (uintptr_t)in) & 3u)) {
        typedef uint32_t __attribute__((may_alias)) copy_word;
        volatile copy_word *to = (volatile copy_word *)out;
        const volatile copy_word *from = (const volatile copy_word *)in;
        size_t words = size / sizeof(copy_word);
        for (size_t i = 0; i < words; ++i)
            to[i] = from[i];
        out += words * sizeof(copy_word);
        in += words * sizeof(copy_word);
        size %= sizeof(copy_word);
    }
    for (size_t i = 0; i < size; ++i)
        out[i] = in[i];
}

static inline int z72_style_valid(const struct z72_style_fixed *style)
{
    if (!style)
        return 0;
    for (unsigned channel = 0; channel < 3; ++channel)
        for (unsigned i = 0; i < 129; ++i)
            if (style->rgb[channel][i] > 4095u ||
                (i && style->rgb[channel][i] < style->rgb[channel][i - 1u]))
                return 0;
    return 1;
}

/* Small signed divide by31 with nearest/ties-away rounding. All other knot
 * intervals divide by32. Avoid a compiler division-runtime dependency on ARM.
 */
static inline int32_t z72_style_div31(int32_t value)
{
    uint32_t n = value < 0 ? (uint32_t)-value : (uint32_t)value;
    n += 15u;
    uint32_t quotient = 0;
    for (unsigned bit = 17; bit-- > 0;)
        if ((31u << bit) <= n) {
            n -= 31u << bit;
            quotient |= 1u << bit;
        }
    return value < 0 ? -(int32_t)quotient : (int32_t)quotient;
}

static inline uint16_t z72_style_rgb(const uint16_t curve[129], uint16_t value)
{
    unsigned index = value >> 5, fraction = value & 31u;
    if (value >= 4095u)
        return curve[128];
    int32_t difference = (int32_t)curve[index + 1u] - curve[index];
    int32_t product = difference * (int32_t)fraction;
    int32_t offset;
    if (index == 127u)
        offset = z72_style_div31(product);
    else
        offset = product < 0 ? -(int32_t)(((uint32_t)-product + 16u) >> 5) :
                               (int32_t)(((uint32_t)product + 16u) >> 5);
    return (uint16_t)((int32_t)curve[index] + offset);
}

static inline int32_t z72_style_delta(const struct z72_style_state *state,
                                      const struct z72_style_fixed *style,
                                      unsigned slot, unsigned node, int limit_paired)
{
    int32_t delta = style->cpxs_delta[slot >> 1][node];
    if (!limit_paired)
        return delta;
    /* Use the common safe interval so both bank updates stay equal. */
    int32_t a = state->cpxs[slot & ~1u][node];
    int32_t b = state->cpxs[slot | 1u][node];
    if (a < -512 || a > 511 || b < -512 || b > 511)
        return 0; /* The existing range check rejects this original pair. */
    int32_t low = -512 - (a < b ? a : b), high = 511 - (a > b ? a : b);
    return delta < low ? low : delta > high ? high : delta;
}

/* The L slot uses the native descriptor for routing and sensor conversion.
 * Replace both CPXS banks with the same Q8 identity. Only live view adds
 * the fitted preview; JPEG gets the full 3D transform after the ISP. */
static inline int32_t z72_style_coefficient(const struct z72_style_state *state,
                                             const struct z72_style_fixed *style,
                                             unsigned slot,unsigned node,int limit_paired,
                                             enum z72_style_chroma_mode mode)
{
    if (mode == Z72_STYLE_LUT_BASE || mode == Z72_STYLE_LUT_PREVIEW) {
        unsigned row = slot >> 1;
        int32_t unit = (row == 0 || row == 3) ? 256 : 0;
        return mode == Z72_STYLE_LUT_BASE ? unit : unit + style->cpxs_delta[row][node];
    }
    return (int32_t)state->cpxs[slot][node] +
        z72_style_delta(state,style,slot,node,limit_paired || mode == Z72_STYLE_LUT_NATIVE_PREVIEW);
}

static inline uint16_t z72_style_knot(const struct z72_style_state *state,
                                       const struct z72_style_fixed *style,
                                       unsigned slot,unsigned node,enum z72_style_chroma_mode mode)
{
    uint16_t value = state->rgb[slot][node];
    if (mode == Z72_STYLE_LUT_BASE || mode == Z72_STYLE_LUT_PREVIEW) {
        /* Live banks are 65 knots. A split 129 has 66 then 63 knots. */
        unsigned index = state->rgb_mode == 1 ? 2u*node : node + ((slot & 1u) ? 66u : 0u);
        value = index == 128 ? 4095u : index*32u;
        if (mode == Z72_STYLE_LUT_BASE) return value;
    }
    return z72_style_rgb(style->rgb[slot >> 1],value);
}

/* C 1.70 root+0x78 publishes four Q12 gains, 257 halfwords plus
 * padding (MAS 102FBC28 -> 102BFAEC -> 1036C0D6, SLA 10098B4A).
 * Keep the native copies separate from the L-slot gains. A delta
 * request may omit all four pointers, including when leaving L. */
static inline int z72_style_tone(struct z72_style_transaction *transaction,int neutral)
{
    struct z72_style_state *next = &transaction->next;
    uint32_t input = transaction->root[30];
    if (input) {
        if (!z72_style_ram(input, 4u * sizeof(uint32_t)))
            return 0;
        const volatile uint32_t *pointers = (const volatile uint32_t *)(uintptr_t)input;
        for (unsigned i = 0; i < 4; ++i) {
            uint32_t address = pointers[i];
            if (!address) continue;
            if (!z72_style_ram(address, sizeof(next->tone[i])))
                return 0;
            z72_style_copy(next->tone[i], (const void *)(uintptr_t)address, sizeof(next->tone[i]));
            next->tone_valid |= 1u << i;
        }
    }
    if (neutral && next->tone_valid == 15u) {
        /* DSC_6221/6222: fit sRGB-encoded +2/3 EV to black-subtracted
         * gray samples. Roll off only above the last measured gray.
         * The native packer stores both Y banks before the UV pair. */
        static const uint16_t gain[257] = {
            4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635,
            4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635, 4635,
            4635, 4635, 4635, 4635, 4635, 4644, 4695, 4744, 4790, 4834, 4874, 4913,
            4949, 4982, 5014, 5043, 5070, 5095, 5119, 5141, 5161, 5179, 5196, 5211,
            5225, 5237, 5249, 5259, 5268, 5276, 5283, 5288, 5293, 5298, 5301, 5303,
            5305, 5306, 5307, 5307, 5306, 5305, 5304, 5302, 5300, 5297, 5294, 5291,
            5288, 5284, 5280, 5276, 5272, 5267, 5263, 5259, 5254, 5249, 5245, 5240,
            5235, 5231, 5226, 5222, 5217, 5213, 5208, 5204, 5200, 5196, 5192, 5188,
            5184, 5181, 5177, 5174, 5171, 5167, 5164, 5161, 5159, 5156, 5153, 5151,
            5149, 5146, 5144, 5142, 5140, 5138, 5137, 5135, 5133, 5132, 5130, 5129,
            5127, 5126, 5125, 5123, 5122, 5121, 5120, 5118, 5117, 5116, 5115, 5113,
            5112, 5110, 5109, 5108, 5106, 5104, 5103, 5101, 5099, 5097, 5095, 5093,
            5091, 5089, 5087, 5084, 5082, 5079, 5077, 5074, 5071, 5068, 5065, 5062,
            5059, 5056, 5053, 5050, 5047, 5044, 5041, 5037, 5034, 5031, 5028, 5025,
            5022, 5019, 5017, 5014, 5012, 5010, 5008, 5006, 5005, 5003, 5003, 5002,
            5002, 5003, 5004, 5005, 5007, 5007, 5006, 5003, 5000, 4995, 4989, 4983,
            4976, 4968, 4959, 4950, 4940, 4930, 4919, 4908, 4896, 4884, 4872, 4859,
            4846, 4833, 4820, 4806, 4793, 4779, 4765, 4751, 4736, 4722, 4707, 4693,
            4678, 4663, 4649, 4634, 4619, 4604, 4589, 4574, 4559, 4544, 4529, 4514,
            4499, 4484, 4469, 4454, 4440, 4425, 4410, 4395, 4380, 4366, 4351, 4336,
            4322, 4307, 4293, 4278, 4264, 4250, 4235, 4221, 4207, 4193, 4179, 4165,
            4151, 4137, 4123, 4110, 4096,
        };
        for (unsigned n = 0; n < 257; ++n) {
            transaction->tone_y[n] = gain[n];
            /* The power branch of sRGB scales chroma by 2^(2/3 / 2.4).
             * Limit it to the luma gain at both ends. */
            transaction->tone_uv[n] = gain[n] < 4966 ? gain[n] : 4966;
        }
        transaction->tone_y[257] = transaction->tone_uv[257] = 0;
        for (unsigned i = 0; i < 4; ++i)
            transaction->tone_pointers[i] = (uint32_t)(uintptr_t)(
                i < 2 ? transaction->tone_y : transaction->tone_uv);
        next->tone_modified = 1;
    } else if (next->tone_modified) {
        for (unsigned i = 0; i < 4; ++i)
            transaction->tone_pointers[i] = (uint32_t)(uintptr_t)next->tone[i];
        next->tone_modified = 0;
        transaction->restored = 1;
    } else return 1;
    transaction->root[30] = (uint32_t)(uintptr_t)transaction->tone_pointers;
    return 1;
}

/* Prepare without changing authoritative state. Return -1 for invalid native
 * pointers,0 to forward the original root,1 to publish transaction.root.
 * Every nonnegative result requires commit ONLY after the original uploader
 * returned success. Its preflight failure must leave authoritative state alone.
 * No external payload pointer survives this synchronous transaction.
 */
static inline int z72_style_prepare_with_limit(const struct z72_style_state *state,
                                                struct z72_style_transaction *transaction,
                                                const uint32_t *root,
                                                const struct z72_style_fixed *style,
                                                unsigned enabled, enum z72_style_chroma_mode chroma_mode,
                                                int limit_paired)
{
    if (!state || !transaction || !z72_style_ram((uintptr_t)root, 53u * 4u))
        return -1;
    struct z72_style_state *next = &transaction->next;
    const unsigned clear_cpxs = chroma_mode == Z72_STYLE_CHROMA_LUMA_ONLY ? 8u :
                                chroma_mode == Z72_STYLE_CHROMA_NONE ? 12u : 0u;
    z72_style_copy(next, state, sizeof(*next));
    z72_style_copy(transaction->root, root, sizeof(transaction->root));
    transaction->applied = transaction->restored = transaction->deferred = 0;
    uint32_t matrix = root[21], rgb_table = root[25], cpxs_table = root[26];
    if (matrix) {
        if (!z72_style_ram(matrix, 176))
            return -1;
        z72_style_copy(next->matrix, (const void *)(uintptr_t)matrix, 176);
        next->matrix_valid = 1;
    }
    uint32_t incoming_rgb = 0;
    if (rgb_table) {
        if (!z72_style_ram(rgb_table, 6u * 4u))
            return -1;
        const volatile uint32_t *pointers = (const volatile uint32_t *)(uintptr_t)rgb_table;
        for (unsigned i = 0; i < 6; ++i) {
            uint32_t pointer = pointers[i];
            if (pointer) {
                if (!z72_style_ram(pointer, Z72_STYLE_RGB_BYTES))
                    return -1;
                z72_style_copy(next->rgb[i], (const void *)(uintptr_t)pointer,
                               Z72_STYLE_RGB_BYTES);
                incoming_rgb |= 1u << i;
            }
        }
    }
    next->rgb_valid |= incoming_rgb;
    if (incoming_rgb == Z72_STYLE_RGB_MASK) {
        next->rgb_mode = 2;
        for (unsigned i = 0; i < 6; ++i)
            next->rgb_kind[i] = (i & 1u) ? 3u : 2u;
    } else if ((incoming_rgb == 0x15u || incoming_rgb == 0x2au) &&
             next->matrix_valid && next->matrix[0x3a] <= 1u &&
             incoming_rgb == (next->matrix[0x3a] ? 0x2au : 0x15u)) {
        next->rgb_mode = 1;
        for (unsigned i = 0; i < 6; ++i)
            if (incoming_rgb & (1u << i))
                next->rgb_kind[i] = 1;
    } else if (incoming_rgb) {
        next->rgb_mode = 0;
        for (unsigned i = 0; i < 6; ++i)
            if (incoming_rgb & (1u << i))
                next->rgb_kind[i] = 0;
    }
    for (unsigned i = 0; i < 22; ++i)
        transaction->cpxs_pointers[i] = 0;
    if (cpxs_table) {
        if (!z72_style_ram(cpxs_table, 22u * 4u))
            return -1;
        const volatile uint32_t *pointers = (const volatile uint32_t *)(uintptr_t)cpxs_table;
        z72_style_copy(transaction->cpxs_pointers, (const void *)(uintptr_t)cpxs_table,
                       sizeof(transaction->cpxs_pointers));
        for (unsigned i = 0; i < 12; ++i) {
            uint32_t pointer = pointers[i];
            if (pointer) {
                if (!z72_style_ram(pointer, Z72_STYLE_CPXS_BYTES))
                    return -1;
                z72_style_copy(next->cpxs[i], (const void *)(uintptr_t)pointer,
                               Z72_STYLE_CPXS_BYTES);
                next->cpxs_valid |= 1u << i;
            }
        }
    }
    uint32_t rgb_mask = next->rgb_mode == 2 ? Z72_STYLE_RGB_MASK :
        next->rgb_mode == 1 && next->matrix_valid && next->matrix[0x3a] <= 1u ?
        (next->matrix[0x3a] ? 0x2au : 0x15u) : 0;
    int ready = enabled && z72_style_valid(style) && rgb_mask &&
        (next->rgb_valid & rgb_mask) == rgb_mask &&
        next->cpxs_valid == Z72_STYLE_CPXS_MASK;
    if (ready) {
        for (unsigned i = 0; i < 6; ++i)
            if (rgb_mask & (1u << i)) {
                unsigned kind = next->rgb_mode == 1 ? 1u : (i & 1u) ? 3u : 2u;
                if (next->rgb_kind[i] != kind)
                    ready = 0;
                unsigned count = next->rgb_mode == 1 ? 65u : (i & 1u) ? 63u : 66u;
                for (unsigned node = 0; node < count; ++node)
                    if (next->rgb[i][node] > 4095u)
                        ready = 0;
            }
        for (unsigned i = clear_cpxs; i < 12; ++i)
            for (unsigned node = 0; node < 32; ++node) {
                int32_t value = z72_style_coefficient(next,style,i,node,limit_paired,chroma_mode);
                /* Restore/defer outside the supported coefficient range. */
                if (value < -512 || value > 511)
                    ready = 0;
            }
    }
    int neutral = ready && (chroma_mode == Z72_STYLE_LUT_BASE || chroma_mode == Z72_STYLE_LUT_PREVIEW);
    if (!z72_style_tone(transaction, neutral))
        return -1;
    if (ready) {
        for (unsigned i = 0; i < 6; ++i) {
            transaction->rgb_pointers[i] = 0;
            if (rgb_mask & (1u << i)) {
                z72_style_copy(transaction->rgb[i], next->rgb[i], Z72_STYLE_RGB_BYTES);
                unsigned count = next->rgb_mode == 1 ? 65u : (i & 1u) ? 63u : 66u;
                for (unsigned node = 0; node < count; ++node)
                    transaction->rgb[i][node] = z72_style_knot(next,style,i,node,chroma_mode);
                transaction->rgb_pointers[i] = (uint32_t)(uintptr_t)transaction->rgb[i];
            }
        }
        /* Master desaturation feeds zero chroma into the mixer. Desaturation
         * in all eight sectors still allows chroma to contribute to luma. */
        for (unsigned i = 0; i < 12; ++i) {
            for (unsigned node = 0; node < 32; ++node)
                transaction->cpxs[i][node] = i < clear_cpxs ? 0 : (int16_t)(
                    z72_style_coefficient(next,style,i,node,limit_paired,chroma_mode));
            transaction->cpxs_pointers[i] = (uint32_t)(uintptr_t)transaction->cpxs[i];
        }
        transaction->root[25] = (uint32_t)(uintptr_t)transaction->rgb_pointers;
        transaction->root[26] = (uint32_t)(uintptr_t)transaction->cpxs_pointers;
        next->rgb_modified |= rgb_mask;
        next->cpxs_modified = Z72_STYLE_CPXS_MASK;
        transaction->applied = 1;
        return 1;
    }
    transaction->deferred = !!enabled;
    /* On OFF or unsupported input, explicitly restore every owned entry, even
     * when the original native request omits both pointer-table families.
     */
    if (next->rgb_modified) {
        if (rgb_table)
            z72_style_copy(transaction->rgb_pointers, (const void *)(uintptr_t)rgb_table,
                           sizeof(transaction->rgb_pointers));
        else
            for (unsigned i = 0; i < 6; ++i)
                transaction->rgb_pointers[i] = 0;
        for (unsigned i = 0; i < 6; ++i)
            if (next->rgb_modified & (1u << i))
                transaction->rgb_pointers[i] = (uint32_t)(uintptr_t)next->rgb[i];
        transaction->root[25] = (uint32_t)(uintptr_t)transaction->rgb_pointers;
    }
    if (next->cpxs_modified) {
        for (unsigned i = 0; i < 12; ++i)
            if (next->cpxs_modified & (1u << i))
                transaction->cpxs_pointers[i] = (uint32_t)(uintptr_t)next->cpxs[i];
        transaction->root[26] = (uint32_t)(uintptr_t)transaction->cpxs_pointers;
    }
    transaction->restored |= !!(next->rgb_modified | next->cpxs_modified);
    next->rgb_modified = next->cpxs_modified = 0;
    return transaction->restored ? 1 : 0;
}

static inline int z72_style_prepare(const struct z72_style_state *state,
                                     struct z72_style_transaction *transaction,
                                     const uint32_t *root,
                                     const struct z72_style_fixed *style,
                                     unsigned enabled, enum z72_style_chroma_mode chroma_mode)
{
#ifdef Z72_STYLE_LIMIT_PAIRED_DELTA
    const int limit_paired = 1;
#else
    const int limit_paired = 0;
#endif
    return z72_style_prepare_with_limit(state,transaction,root,style,enabled,chroma_mode,limit_paired);
}

static inline void z72_style_commit(struct z72_style_state *state,
                                     const struct z72_style_transaction *transaction)
{
    z72_style_copy(state, &transaction->next, sizeof(*state));
}

#endif
