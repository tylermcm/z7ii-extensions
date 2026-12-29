/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_NLOG_COMPLETION_H
#define Z72_MOVIE_NLOG_COMPLETION_H

#include "code_copy.h"

typedef void (*nlog_wait_result)(z72_u32 work,z72_u32 observed,z72_u32 expected,z72_u32 result);

enum {
    NLOG_DONE_SLOT = 0xb2bd0f98u, NLOG_DONE_NATIVE = 0x10269d37u,
    NLOG_DONE_SIZE = 0x154, NLOG_DONE_EVENT_LITERAL = 0x4f0, NLOG_DONE_HDMI_MASK=0xb2bddd98u,
    NLOG_DONE_STUBS = NLOG_DONE_EVENT_LITERAL+4
};

static const z72_u32 nlog_done_calls[][2]={
    {0x08au,0x10263a5bu}, {0x092u,0x102bc335u}, {0x0d6u,0x1026aa2bu},
    {0x0fcu,0x103610d3u}, {0x112u,0x102663a3u}, {0x11cu,0x10269567u},
    {0x122u,0x1026aa51u}, {0x128u,0x10269a6fu}, {0x148u,0x102cced5u},
};

/* The native entry is 2 modulo 4. Keep that alignment for literal loads. */
static _Alignas(64) unsigned char nlog_done_code[NLOG_DONE_STUBS+sizeof(nlog_done_calls)+8];
static nlog_wait_result nlog_done_wait_sink;
static z72_u32 nlog_done_enabled;

static __attribute__((used,noinline)) void nlog_done_notify(z72_u32 work, z72_u32 status,
                                                          z72_u32 expected,z72_u32 result)
{
    if (__atomic_load_n(&nlog_done_enabled,__ATOMIC_ACQUIRE))
        nlog_done_wait_sink(work,status,expected,result);
}

/* r5 holds the work item in the native caller. Preserve the original wait
 * result and let the native copy do timeout handling, accounting and display. */
static __attribute__((naked)) z72_u32 nlog_done_wait(void)
{
    __asm__ volatile(
        "push {r4, lr}\n"
        "push {r0-r3}\n"
        "movw r4, #0x1193\n"
        "movt r4, #0x1036\n"
        "blx r4\n"
        "str r0, [sp]\n"
        "mov r3, r0\n"
        "mov r0, r5\n"
        "ldr r1, [sp, #8]\n"
        "ldr r1, [r1]\n"
        "ldr r2, [sp, #4]\n"
        "bl nlog_done_notify\n"
        "pop {r0-r3}\n"
        "pop {r4, pc}\n");
}

static z72_u32 nlog_done_dispatch(z72_u32 context)
{
    z72_u32 entry=(z72_u32)(nlog_done_code+2)|1u;
    return ((z72_u32 (*)(z72_u32))entry)(context);
}

/* Build the wait observer before any dispatch table can call it. */
static inline z72_u32 nlog_completion_watch_prepare(nlog_wait_result sink)
{
    if (!sink) return 0;
    if (!nlog_done_wait_sink) {
        const z72_u32 entry=(z72_u32)nlog_done_code+2u;
        if (*(const volatile z72_u32 *)0x1026a224u!=0xb1864864u ||
            copy_code(nlog_done_code+2,NLOG_DONE_NATIVE&~1u,NLOG_DONE_SIZE,0xe3fa8aacu)) return 0;
        *(z72_u32 *)(nlog_done_code+NLOG_DONE_EVENT_LITERAL)=0xb1864864u;
        z72_u32 stub=(z72_u32)nlog_done_code+NLOG_DONE_STUBS;
        for (z72_u32 i=0;i<sizeof(nlog_done_calls)/sizeof(nlog_done_calls[0]);++i,stub+=8u)
            write_call(entry+nlog_done_calls[i][0],stub,nlog_done_calls[i][1]);
        write_call(entry+0x0ccu,stub,(z72_u32)nlog_done_wait);
        clean_code(nlog_done_code,sizeof(nlog_done_code));
        sync_code();
        nlog_done_wait_sink=sink;
    }
    return nlog_done_wait_sink==sink;
}
#endif
