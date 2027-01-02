/**
 * @file startup.S
 * @brief 通用 Cortex-M 启动文件
 * @author N1netyNine99
 *
 * 提供向量表、ek_reset_handler、默认异常处理和 SystemInit 弱桩。
 * Cortex-M 目标由 ek_platform 默认编译，编译时必须能通过 include
 * 搜索路径找到 ek_conf.h；EK_CONF_PATH 仅用于配置校验。
 *
 * 外部 IRQ 的向量绑定方式：
 *   - EKCFG_ARCH_RAM_VECTOR=1：启动期通过 VTOR 重定向至 SRAM 向量表，零开销硬件跳转
 *   - EKCFG_ARCH_RAM_VECTOR=0：默认指向 IPSR 软件分发跳板 ek_irq_dispatch，无 VTOR 依赖
 *   两种模式均统一通过以下上层 API 注册：
 *   1. EK_DEFINE_ARCH_IRQ(n, handler)（需 EKCFG_EXPORT=1 或 EKCFG_STATIC_ALLOC=1）
 *   2. 运行时调用 ek_arch_irq_install(n, handler)
 *
 * @note EKCFG_ARCH_IRQ_COUNT 必须能被汇编器求值，写成 (91) 这类纯整数
 *       表达式，不要使用 U 后缀。
 * @note 本文件与厂商 startup 文件互斥，不能同时参与链接。
 */

.syntax unified
.thumb

#include "ek/conf_internal.h"

.weak _sitcmram
.weak _stcmram
.weak _etcmram

.weak _ek_clib_tls_boot_init
.weak __libc_init_array

.section .ek_vectors, "a", %progbits
.global __ek_vectors
.type __ek_vectors, %object
__ek_vectors:
    .word _sp
    .word ek_reset_handler
    .word ek_nmi_handler
    .word ek_hardfault_handler
    .word ek_memmanage_handler
    .word ek_busfault_handler
    .word ek_usagefault_handler
    .word 0
    .word 0
    .word 0
    .word 0
    .word ek_svc_handler
    .word ek_debugmon_handler
    .word 0
    .word ek_pendsv_handler
    .word ek_systick_handler

#if (EKCFG_ARCH == 1) && (EKCFG_ARCH_RAM_VECTOR == 0)
.rept EKCFG_ARCH_IRQ_COUNT
    .word ek_irq_dispatch
.endr
#else
.rept EKCFG_ARCH_IRQ_COUNT
    .word ek_default_irq_handler
.endr
#endif
.size __ek_vectors, . - __ek_vectors

.section .text.ek_default_irq_handler, "ax", %progbits
.weak ek_default_irq_handler
.type ek_default_irq_handler, %function
.thumb_func
ek_default_irq_handler:
    b ek_default_irq_handler
.size ek_default_irq_handler, . - ek_default_irq_handler

#if (EKCFG_ARCH == 1) && (EKCFG_ARCH_RAM_VECTOR == 0)
.extern g_arch_irq_table

.section .text.ek_irq_dispatch, "ax", %progbits
.weak ek_irq_dispatch
.type ek_irq_dispatch, %function
.thumb_func
ek_irq_dispatch:
    mrs  r0, ipsr                    /* 读取当前异常号 (16 + irqn) */
    subs r0, r0, #16                 /* 计算外部中断编号 irqn (0 .. N-1) */
    ldr  r1, =g_arch_irq_table       /* 加载软件中断分发表基址 */
    lsls r0, r0, #2                  /* irqn * 4 字节偏移 */
    ldr  r1, [r1, r0]                /* 取出已注册的 ISR 入口 */
    cmp  r1, #0                      /* 未注册 (NULL) 时回落到默认处理桩 */
    bne  .Lek_irq_dispatch_jump
    ldr  r1, =ek_default_irq_handler
.Lek_irq_dispatch_jump:
    bx   r1                          /* 尾调用跳转至 ISR，返回仍走硬件 EXC_RETURN */
.size ek_irq_dispatch, . - ek_irq_dispatch
#endif

.weak ek_arch_coredump
.thumb_set ek_arch_coredump, ek_default_irq_handler

.macro EK_FAULT_HANDLER name
.section .text.\name, "ax", %progbits
.weak \name
.type \name, %function
.thumb_func
\name:
    b ek_arch_coredump
.size \name, . - \name
.endm

EK_FAULT_HANDLER ek_hardfault_handler
EK_FAULT_HANDLER ek_memmanage_handler
EK_FAULT_HANDLER ek_busfault_handler
EK_FAULT_HANDLER ek_usagefault_handler

.weak ek_nmi_handler
.thumb_set ek_nmi_handler, ek_default_irq_handler

.weak ek_svc_handler
.thumb_set ek_svc_handler, ek_default_irq_handler

.weak ek_debugmon_handler
.thumb_set ek_debugmon_handler, ek_default_irq_handler

.weak ek_pendsv_handler
.thumb_set ek_pendsv_handler, ek_default_irq_handler

.weak ek_systick_handler
.thumb_set ek_systick_handler, ek_default_irq_handler

.section .text.ek_reset_handler, "ax", %progbits
.weak ek_reset_handler
.type ek_reset_handler, %function
.thumb_func
ek_reset_handler:
    ldr r0, =_sp
    mov sp, r0

    /* .data: FLASH -> RAM */
    ldr r0, =_sdata
    ldr r1, =_edata
    ldr r2, =_sidata
.Lek_copy_data:
    cmp r0, r1
    bhs .Lek_copy_data_done
    ldr r3, [r2]
    adds r2, r2, #4
    str r3, [r0]
    adds r0, r0, #4
    b .Lek_copy_data
.Lek_copy_data_done:

    /* .bss 清零 */
    ldr r0, =_sbss
    ldr r1, =_ebss
    movs r3, #0
.Lek_zero_bss:
    cmp r0, r1
    bhs .Lek_zero_bss_done
    str r3, [r0]
    adds r0, r0, #4
    b .Lek_zero_bss
.Lek_zero_bss_done:

    ldr r0, =_stcmram
    ldr r1, =_etcmram
    ldr r2, =_sitcmram
    cmp r0, r1
    bhs .Lek_copy_tcmram_done
    cmp r2, #0
    beq .Lek_copy_tcmram_done
.Lek_copy_tcmram:
    cmp r0, r1
    bhs .Lek_copy_tcmram_done
    ldr r3, [r2]
    adds r2, r2, #4
    str r3, [r0]
    adds r0, r0, #4
    b .Lek_copy_tcmram
.Lek_copy_tcmram_done:

#if defined(__ARM_FP) && (__ARM_FP != 0)
    ldr r0, =0xE000ED88
    ldr r1, [r0]
    ldr r2, =0x00F00000
    orr r1, r1, r2
    str r1, [r0]
    dsb
    isb
#endif

    bl SystemInit

    ldr r3, =_ek_clib_tls_boot_init
    cmp r3, #0
    beq .Lek_no_tls_init
    blx r3
.Lek_no_tls_init:

    ldr r3, =__libc_init_array
    cmp r3, #0
    beq .Lek_no_libc_init
    blx r3
.Lek_no_libc_init:

#if defined(EKCFG_BOOT) && (EKCFG_BOOT == 1) && (!defined(EKCFG_BOOT_ROLE) || (EKCFG_BOOT_ROLE == 0))
    bl ek_boot_main
#else
    bl main
#endif
.Lek_main_returned:
    b .Lek_main_returned
.size ek_reset_handler, . - ek_reset_handler

.section .text.SystemInit, "ax", %progbits
.weak SystemInit
.type SystemInit, %function
.thumb_func
SystemInit:
    bx lr
.size SystemInit, . - SystemInit
