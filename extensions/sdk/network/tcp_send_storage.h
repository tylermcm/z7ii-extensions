/* SPDX-License-Identifier: MIT */
#ifndef Z72_TCP_SEND_STORAGE_H
#define Z72_TCP_SEND_STORAGE_H

#include "card_read.h"
#include "tcp_send_buffer.h"
#include "wireless.h"
#include "work_buffer.h"

static void tcp_allocate_send_buffer(struct z72_buffer *storage)
{
    if (!z72_wireless_acquire(storage,TCP_LARGE_SEND_BYTES,TCP_LARGE_SEND_BYTES)) return;
    publish(storage->data,TCP_LARGE_SEND_BYTES);
    invalidate(storage->data,TCP_LARGE_SEND_BYTES);
}

static inline void tcp_free_send_buffer(struct z72_buffer *storage)
{
    invalidate(storage->data,TCP_LARGE_SEND_BYTES);
    z72_buffer_release(storage);
}

#endif
