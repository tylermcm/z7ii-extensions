/* SPDX-License-Identifier: MIT */
#ifndef Z72_PEOPLE_PARALLEL_H
#define Z72_PEOPLE_PARALLEL_H
#include "subject_af_slave_task.h"

/* Only the slave AF worker submits layers. The second core takes the lower
 * half. Finish each layer before reusing either side of the workspace union. */
enum { ROWS_IDLE, ROWS_READY, ROWS_RUNNING };
static struct {
    unsigned state, layer;
    int id;
} people_rows;

/* The depthwise layers need full-image coordinates at the split. */
static void people_half(unsigned layer, unsigned lower, const unsigned char *pixels)
{
    const struct bird_ts_layer *l = &people_ts_s1_layers[layer];
    int16_t *a = people_ts_ws.s1.scratch.s4_a, *b = people_ts_ws.s1.main.s4_b;
    int16_t *c = people_ts_ws.s1.scratch.p3_dw, *d = people_ts_ws.s1.main.p3;
    unsigned y = lower * 32u;
    switch (layer) {
    case 0:
        people_ts_s4_stem(pixels, a + y * 96u * 16u, 32u);
        break;
    case 1:
        bird_ts_conv_dw_rows(a, b, 96u, 64u, l, y, y + 32u);
        break;
    case 2:
        bird_ts_conv_dw_rows(b, c, 96u, 64u, l, y / 2u, y / 2u + 16u);
        break;
    case 3:
        bird_ts_conv_pw(c + lower * 16u * 48u * 16u, d + lower * 16u * 48u * 28u, 48u, 16u, l, 1);
        break;
    case 4:
    case 6: {
        /* Fuse the following pointwise layer on these same output rows.
         * Neither half may overwrite the other half's depthwise input. */
        int16_t *p4 = people_ts_ws.s1.scratch.net.p4;
        int16_t *t = people_ts_ws.s1.scratch.net.t0;
        int16_t *out = layer == 4 ? p4 : people_ts_ws.s1.scratch.net.aux.p4_ctx;
        unsigned offset = lower * 8u * 24u;
        bird_ts_conv_dw_rows(layer == 4 ? d : p4, t, layer == 4 ? 48u : 24u,
                             layer == 4 ? 32u : 16u, l, lower * 8u, lower * 8u + 8u);
        bird_ts_conv_pw(t + offset * l->in, out + offset * 36u, 24u, 8u, l + 1, 1);
        break;
    }
    case 20: {
        /* The original P3 input stays intact until both halves finish. */
        int16_t *f = people_ts_ws.s1.scratch.fine.features;
        int16_t *map = people_ts_ws.s1.scratch.fine.map;
        unsigned offset = lower * 16u * 48u;
        bird_ts_conv_dw_rows(d, f, 48u, 32u, l, lower * 16u, lower * 16u + 16u);
        bird_ts_conv_pw(f + offset * 28u, map + offset * 12u, 48u, 16u, &people_ts_s1_layers[22], 0);
        break;
    }
    }
}

#define PEOPLE_RTOS(addr,...) ((int (*)(__VA_ARGS__))(addr))
static void people_helper(void)
{
    for (;;) {
        if (PEOPLE_RTOS(0x1003edd0u,int)(-1) < 0) {
            PEOPLE_RTOS(0x10036009u,unsigned)(5u);
            continue;
        }
        unsigned expected = ROWS_READY;
        if (!__atomic_compare_exchange_n(&people_rows.state, &expected, ROWS_RUNNING, 0,
                                         __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) continue;
        people_half(people_rows.layer, 1u, (const unsigned char *)people_ts_ws.s1.main.s4_b);
        __atomic_store_n(&people_rows.state, ROWS_IDLE, __ATOMIC_RELEASE);
    }
}

static int people_parallel_split(unsigned layer, const unsigned char *pixels)
{
    if (people_rows.id > 0) {
        people_rows.layer = layer;
        __atomic_store_n(&people_rows.state, ROWS_READY, __ATOMIC_RELEASE);
        PEOPLE_RTOS(0x1003f000u,int)(people_rows.id);
    }
    people_half(layer, 0u, pixels);
    unsigned expected = ROWS_READY;
    if (people_rows.id < 0 ||
        __atomic_compare_exchange_n(&people_rows.state, &expected, ROWS_IDLE, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        people_half(layer, 1u, pixels + 128u * FACE_IMAGE_WIDTH);
        return 1;
    }
    for (unsigned n = 0; __atomic_load_n(&people_rows.state, __ATOMIC_ACQUIRE) != ROWS_IDLE; ++n) {
        if (n == 32u) {
            people_rows.id = -1;
            return 0;
        }
        PEOPLE_RTOS(0x10036009u,unsigned)(1u);
    }
    return 1;
}

static int people_parallel_stem(const unsigned char *pixels)
{
    static const struct z72_af_slave_task task = Z72_AF_SLAVE_TASK(people_helper,1);
    /* A timed-out helper retains the entire workspace until its release. */
    if (__atomic_load_n(&people_rows.state, __ATOMIC_ACQUIRE) != ROWS_IDLE) return 0;
    if (!people_rows.id) {
        int id = PEOPLE_RTOS(0x1003bc3cu,const void *)(&task);
        people_rows.id = id > 0 && PEOPLE_RTOS(0x1003c2f0u,int,unsigned)(id,0) >= 0 ? id : -1;
    }
    const unsigned half = 128u * FACE_IMAGE_WIDTH;
    if (people_rows.id > 0) {
        /* s4_b is unused until layer 1. A late helper must never read the
         * shared mailbox after the AF worker has returned a missed frame. */
        bird_word *copy = (bird_word *)people_ts_ws.s1.main.s4_b;
        const bird_word *source = (const bird_word *)(pixels + half);
        for (unsigned i = 0; i < half / sizeof(*copy); ++i) copy[i] = source[i];
    }
    for (unsigned layer = 0; layer < 4; ++layer)
        if (!people_parallel_split(layer, pixels)) return 0;
    return 1;
}
#undef PEOPLE_RTOS
#endif
