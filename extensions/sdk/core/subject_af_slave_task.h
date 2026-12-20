/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_SLAVE_TASK_H
#define Z72_SUBJECT_AF_SLAVE_TASK_H

#include <stdint.h>

/* C 1.70 slave tk_cre_tsk checks the processor mask at +0x2c when bit 17
 * is set (0x1003bcd4), then installs it into the TCB at +0xd4. */
struct z72_af_slave_task {
    uint32_t exinf,attributes;
    void (*entry)(void);
    uint32_t priority,stack_size,reserved[6],affinity;
};
_Static_assert(__builtin_offsetof(struct z72_af_slave_task,affinity)==0x2c,"slave task affinity offset");
#define Z72_AF_SLAVE_TASK(fn,mask) \
    {.attributes=(mask) ? 0x20001u : 1u,.entry=(fn),.priority=80,.stack_size=8192,.affinity=(mask)}
#endif
