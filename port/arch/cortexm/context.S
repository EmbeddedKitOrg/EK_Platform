/**
 * @file context.S
 * @brief Cortex-M RTOS 首个线程启动与 PendSV 上下文切换汇编实现
 * @author N1netyNine99
 */

#include "ek/conf_internal.h"

#if (EKCFG_ARCH == 1) && (EKCFG_OS == 1)

.syntax unified    
.thumb             

.extern g_cur_thrd
.extern g_next_thrd
.extern _sp
#if EKCFG_OS_TLS == 1
.extern os_tls_switch
#endif

.section .text.ek_arch_start_first_thread, "ax", %progbits
.global ek_arch_start_first_thread
.type ek_arch_start_first_thread, %function
.thumb_func
ek_arch_start_first_thread:

    /* 重置 MSP 到栈顶，回收 main() 启动阶段占用的主栈 */
    ldr r0, =_sp
    msr msp, r0

    ldr r1, =g_cur_thrd /* r1 = &g_cur_thrd */
    ldr r1, [r1]        /* r1 = g_cur_thrd */
#if EKCFG_OS_TLS == 1
    ldr  r0, [r1, #4]   /* r0 = g_cur_thrd->arch.tls */
    cmp  r0, #0
    beq  .Lfirst_skip_tls
    push {r1, r2}       /* 保持 MSP 8 字节对齐并保存 r1 */
    bl   os_tls_switch
    pop  {r1, r2}
.Lfirst_skip_tls:
#endif
    ldr r0, [r1]        /* r0 = g_cur_thrd->arch.sp */

    /* 从伪造栈帧弹出 sf_save */
#if defined(__ARM_FP) && (__ARM_FP != 0)
    ldr   lr, [r0], #4
    ldmia r0!, {r4-r11}
#else
    ldmia r0!, {r4-r11}
    ldr   lr, =0xFFFFFFFD
#endif

    /* hw_save 起点交给 psp */
    msr psp, r0

    /* 切回特权 Thread，清零 FPCA 浮点活动标志 */
    movs r0, #0
    msr control, r0
    isb

    cpsie i
    bx lr
    
.size ek_arch_start_first_thread, . - ek_arch_start_first_thread

/* 强别名覆写 startup.S 中的弱向量 ek_svc_handler，使 RTOS 不再强依赖 RAM 向量表 */
.global ek_svc_handler
.thumb_set ek_svc_handler, ek_arch_start_first_thread

.section .text.ek_arch_switch_thread, "ax", %progbits
.global ek_arch_switch_thread
.type ek_arch_switch_thread, %function
.thumb_func
ek_arch_switch_thread:

    mrs r3, primask
    cpsid i

    /* 保存当前运行线程上下文 */
    ldr r2, =g_cur_thrd       /* r2 = &g_cur_thrd */
    ldr r1, [r2]              /* r1 = g_cur_thrd */
    cbz r1, .Lswitch_thrd_ptr /* 若无当前线程则跳过保存，直接切入 g_next_thrd */

    mrs r0, psp /* r0 = 当前线程 PSP */

#if defined(__ARM_FP) && (__ARM_FP != 0)
    /* 若 EXC_RETURN bit4 == 0，说明硬件压了 s0-s15+fpscr，软件需补压 s16-s31 */
    tst      lr, #0x10
    it       eq
    vstmdbeq r0!, {s16-s31}

    /* 按从高到低地址反向压入：先 r4-r11，再在最底端放 exc_return */
    stmdb    r0!, {r4-r11}
    str      lr, [r0, #-4]!
#else
    stmdb    r0!, {r4-r11}
#endif

    str r0, [r1] /* g_cur_thrd->arch.sp = sp */

#if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0
    push {r1-r3, lr}                  /* 8 字节对齐，压在 MSP 主栈上，即使线程 PSP 已爆栈也安全 */
    mov  r0, r1                       /* r0 = g_cur_thrd */
    bl   kernel_stackoverflow_check   /* C 检测函数，定义在 kernel.c */
    pop  {r1-r3, lr}
#endif

#if EKCFG_OS_KERNEL_STATS == 1
    push {r1-r3, lr}                  /* 8 字节对齐，压在 MSP 主栈上，即使线程 PSP 已爆栈也安全 */
    mov  r0, r1                       /* r0 = g_cur_thrd */
    bl   kernel_thread_time           /* 统计当前这个线程的运行时间，定义在 kernel.c */
    pop  {r1-r3, lr}
#endif

.Lswitch_thrd_ptr:
    /* 切换当前线程指针至目标线程 */
    ldr r1, =g_next_thrd /* r1 = &g_next_thrd */
    ldr r1, [r1]         /* r1 = g_next_thrd */
    str r1, [r2]         /* g_cur_thrd = g_next_thrd */

#if EKCFG_OS_TLS == 1
    ldr  r0, [r1, #4]    /* r0 = g_next_thrd->arch.tls */
    cmp  r0, #0
    beq  .Lswitch_skip_tls
    push {r1-r3, lr}     /* 8 字节对齐，运行于 MSP 主栈 */
    bl   os_tls_switch
    pop  {r1-r3, lr}
.Lswitch_skip_tls:
#endif

    /* 恢复目标线程上下文 */
    ldr r0, [r1]         /* r0 = g_next_thrd->arch.sp */

#if defined(__ARM_FP) && (__ARM_FP != 0)
    ldr      lr, [r0], #4        /* 弹出 exc_return */
    ldmia    r0!, {r4-r11}       /* 弹出 r4-r11 */
    tst      lr, #0x10
    it       eq
    vldmiaeq r0!, {s16-s31}      /* 若上次切走时用过 FPU，恢复 s16-s31 */
#else
    ldmia    r0!, {r4-r11}
    ldr      lr, =0xFFFFFFFD
#endif

    msr   psp, r0
    msr   primask, r3
    isb
    bx    lr

.size ek_arch_switch_thread, . - ek_arch_switch_thread

/* 强别名覆写 startup.S 中的弱向量 ek_pendsv_handler，使 RTOS 不再强依赖 RAM 向量表 */
.global ek_pendsv_handler
.thumb_set ek_pendsv_handler, ek_arch_switch_thread

#endif /* (EKCFG_ARCH == 1) && (EKCFG_OS == 1) */
