/* SPDX-License-Identifier: MIT */
#ifndef Z72_ISP_PEER_H
#define Z72_ISP_PEER_H

#include "slave_peer.h"
#include "../flexible_color/flexible_style_tables.h"

enum { ISP_PEER_PROTOCOL=0x49535037u, ISP_PEER_VERSION=6u, ISP_PEER_READY=0x4953504fu };

struct z72_isp_capture_stats {
    uint32_t applied[2],restored[2],deferred[2];
};

struct isp_peer_selection {
    _Alignas(64) uint32_t enabled;
    uint32_t chroma,limit_paired;
    struct z72_style_fixed style;
};

struct isp_peer {
    /* The main E6 owns the generation and alternating payloads. */
    _Alignas(64) uint32_t generation;
    /* All writes to this cache line come from the slave E6. */
    _Alignas(64) struct { uint32_t ready; struct z72_isp_capture_stats stats; } capture;
    struct isp_peer_selection selection[2];
};

/* Serialize connect/set through the feature's color publication mutex. A NULL
 * style publishes OFF. The reader reports only slave-owned capture counts. */
int z72_isp_peer_connect(void);
int z72_isp_peer_set(const struct z72_style_fixed *style,enum z72_style_chroma_mode chroma,int limit_paired);
void z72_isp_peer_read_stats(struct z72_isp_capture_stats *stats);

#ifdef Z72_ISP_SLAVE_SERVICE
extern struct isp_peer z72_isp_slave_mailbox;
int z72_isp_slave_start(void);
#endif

#endif
