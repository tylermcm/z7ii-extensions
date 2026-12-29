/* SPDX-License-Identifier: MIT */
.syntax unified
.thumb
.text
.cfi_sections .debug_frame
.p2align 2
.global z72_debug_checkpoint
.hidden z72_debug_checkpoint
.type z72_debug_checkpoint,%function
.thumb_func
z72_debug_checkpoint:
    .cfi_startproc
    .cfi_def_cfa sp, 0
    .cfi_same_value lr
.Lcheckpoint:
    sub.w sp, sp, #72
    .cfi_def_cfa_offset 72
    stmia.w sp, {r0-r12}
    add.w r0, sp, #72
    str r0, [sp, #52]
    str lr, [sp, #56]
    .cfi_offset lr, -16
    adr.w r0, .Lcheckpoint
    str r0, [sp, #60]
    mrs r0, cpsr
    orr.w r0, r0, #0x20
    str r0, [sp, #64]
    mov r0, sp
    bl z72_debug_capture
    ldr lr, [sp, #56]
    .cfi_same_value lr
    add.w sp, sp, #72
    .cfi_def_cfa_offset 0
    bx lr
    .cfi_endproc
.size z72_debug_checkpoint, .-z72_debug_checkpoint
