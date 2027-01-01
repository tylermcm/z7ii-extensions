/* SPDX-License-Identifier: MIT */
#ifndef Z72_MOVIE_MUX_SHADOWS_H
#define Z72_MOVIE_MUX_SHADOWS_H
#include "code_copy.h"

enum {
    MUX_TASK_SLOT=0xb1f2d84cu, MUX_TASK_NATIVE=0x104df59du,
    MUX_TASK_SIZE=0x418, MUX_CLOSE_SIZE=0x264
};

/* Preserve the native mux task and close path. Each copy includes its
 * literal pool so untouched PC-relative loads retain their offsets. */
static const z72_u32 movie_mux_task_calls[][2]={
    {0x022u,0x104de969u}, {0x02au,0x104dfe1fu}, {0x036u,0x104de969u}, {0x03eu,0x104dea9fu},
    {0x086u,0x104de969u}, {0x08eu,0x104df181u}, {0x096u,0x104dfe0du}, {0x0a2u,0x104de969u},
    {0x0aau,0x104dea9fu}, {0x0eau,0x104de969u}, {0x0f2u,0x104df061u}, {0x0fau,0x104dfd7du},
    {0x104u,0x104dfdfbu}, {0x110u,0x104de969u}, {0x118u,0x104dea9fu}, {0x158u,0x104de969u},
    {0x160u,0x104defddu}, {0x168u,0x104dfdedu}, {0x174u,0x104de969u}, {0x17cu,0x104dea9fu},
    {0x1bau,0x104de969u}, {0x1cau,0x104dfdabu}, {0x1d6u,0x104de969u}, {0x1deu,0x104dea9fu},
    {0x220u,0x104de969u}, {0x23cu,0x104dfd9bu}, {0x248u,0x104de969u}, {0x256u,0x104dea9fu},
    {0x25eu,0x104de9efu}, {0x26eu,0x104dea31u}, {0x286u,0x104de9efu}, {0x2a2u,0x104de9a3u},
    {0x2aeu,0x104de969u},
};
static const z72_u32 movie_mux_close_calls[][2]={
    {0x00cu,0x10360f19u}, {0x030u,0x10360f44u}, {0x038u,0x10360f13u}, {0x042u,0x104dfd9bu},
    {0x058u,0x104dfd7du}, {0x070u,0x10520975u}, {0x076u,0x104deac7u}, {0x086u,0x10536d83u},
    {0x08cu,0x10520f63u}, {0x090u,0x104deac7u}, {0x09au,0x10537045u}, {0x0a2u,0x1053706fu},
    {0x0aau,0x10520f57u}, {0x0aeu,0x104deac7u}, {0x0b6u,0x10536d83u}, {0x0c2u,0x104deac7u},
    {0x0cau,0x10536d9bu}, {0x0d4u,0x10360f13u}, {0x0dau,0x104dfd9bu}, {0x0f6u,0x10536c49u},
    {0x114u,0x104de9a3u},
};
static _Alignas(64) unsigned char movie_mux_task[MUX_TASK_SIZE+sizeof(movie_mux_task_calls)+24];
static _Alignas(64) unsigned char movie_mux_close[MUX_CLOSE_SIZE+sizeof(movie_mux_close_calls)+8];

static z72_u32 movie_mux_relocate(unsigned char *code,z72_u32 size,
                                 const z72_u32 calls[][2],z72_u32 count)
{
    z72_u32 stub=(z72_u32)code+size;
    for (z72_u32 i=0;i<count;++i,stub+=8u)
        write_call((z72_u32)code+calls[i][0],stub,calls[i][1]);
    return stub;
}

static int movie_mux_prepare(z72_u32 open,z72_u32 split,z72_u32 header)
{
    if (*(volatile z72_u32 *)Z72_MUX_CONTROL_SLOT!=Z72_MUX_CONTROL || *(volatile z72_u32 *)MUX_TASK_SLOT!=MUX_TASK_NATIVE ||
        copy_code(movie_mux_task,MUX_TASK_NATIVE&~1u,MUX_TASK_SIZE,0xae9e7b13u) ||
        copy_code(movie_mux_close,0x104deaf0u,MUX_CLOSE_SIZE,0x9832d685u)) return 0;

    z72_u32 stub=movie_mux_relocate(movie_mux_task,MUX_TASK_SIZE,movie_mux_task_calls,
                                    sizeof(movie_mux_task_calls)/sizeof(movie_mux_task_calls[0]));
    write_call((z72_u32)movie_mux_task+0x04au,stub,open);
    write_call((z72_u32)movie_mux_task+0x1c2u,stub+8u,split);
    write_call((z72_u32)movie_mux_task+0x22cu,stub+16u,(z72_u32)movie_mux_close|1u);
    stub=movie_mux_relocate(movie_mux_close,MUX_CLOSE_SIZE,movie_mux_close_calls,
                            sizeof(movie_mux_close_calls)/sizeof(movie_mux_close_calls[0]));
    write_call((z72_u32)movie_mux_close+0x0beu,stub,header);
    return 1;
}

static int movie_mux_publish(void)
{
    clean_code(movie_mux_task,sizeof(movie_mux_task));
    clean_code(movie_mux_close,sizeof(movie_mux_close));
    sync_code();
    z72_u32 expected=MUX_TASK_NATIVE;
    return __atomic_compare_exchange_n((volatile z72_u32 *)MUX_TASK_SLOT,&expected,
                                       (z72_u32)movie_mux_task|1u,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
}
#endif
