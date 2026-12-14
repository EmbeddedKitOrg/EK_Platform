/**
 * @file fault.S
 * @brief Cortex-M 故障异常通用汇编入口（捕获寄存器现场并转交 C 侧 Coredump）
 * @author N1netyNine99
 */

#include "ek/conf_internal.h"

#if EKCFG_ARCH == 1

.syntax unified
.thumb

.extern ek_arch_coredump_c

.section .text.ek_arch_coredump, "ax", %progbits
.global ek_arch_coredump
.type ek_arch_coredump, %function
.thumb_func
ek_arch_coredump:
#if defined(__ARM_ARCH_6M__)
    movs   r0, #4
    mov    r1, lr
    tst    r0, r1
    beq    .Lhf_from_msp
    mrs    r0, psp
    b      .Lhf_save_sf
.Lhf_from_msp:
    mrs    r0, msp
.Lhf_save_sf:
    mov    r2, lr
    mov    r3, r11
    push   {r3}
    mov    r3, r10
    push   {r3}
    mov    r3, r9
    push   {r3}
    mov    r3, r8
    push   {r3}
    push   {r4-r7}
    mov    r1, sp
    bl     ek_arch_coredump_c
#else
    /* r0 = 触发异常时的硬件压栈帧指针（MSP 或 PSP） */
    tst    lr, #4
    ite    eq
    mrseq  r0, msp
    mrsne  r0, psp

    /* 在 MSP 上保存软件未压栈寄存器，与 struct cm_sf_frame 布局严格一致 */
    stmdb  sp!, {r4-r11}
#if defined(__ARM_FP) && (__ARM_FP != 0)
    str    lr, [sp, #-4]!
#endif
    mov    r1, sp
    mov    r2, lr

    /* 保证进入 C 函数时 MSP 严格 8 字节对齐（AAPCS） */
    mov    r3, sp
    bic    r3, r3, #7
    mov    sp, r3

    b      ek_arch_coredump_c
#endif

.size ek_arch_coredump, . - ek_arch_coredump

#endif /* EKCFG_ARCH == 1 */
