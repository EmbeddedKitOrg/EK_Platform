/**
 * @file arch_rtos.c
 * @brief Cortex-M RTOS 线程栈初始化与调度触发实现
 * @author N1netyNine99
 */

#include "cm_priv.h"

#if (EKCFG_ARCH == 1) && defined(EKCFG_OS) && (EKCFG_OS == 1)

#    include "ek/os/thread.h"

extern void thread_entry_wrapper(ek_os_thread_fn_t entry, void *arg);

#    if (EKCFG_ARCH_RAM_VECTOR == 1) && (EKCFG_EXPORT == 1 || EKCFG_STATIC_ALLOC == 1)
extern void ek_arch_start_first_thread(void);
extern void ek_arch_switch_thread(void);
/* 开启 RAM 向量表时仍安装一次 */
EK_DEFINE_ARCH_IRQ(SVCall_IRQn, ek_arch_start_first_thread);
EK_DEFINE_ARCH_IRQ(PendSV_IRQn, ek_arch_switch_thread);
#    endif

__EK_NO_RETURN void ek_arch_sched_start(void)
{
    NVIC_SetPriority(PendSV_IRQn, 0xFFU);
    NVIC_SetPriority(SVCall_IRQn, 0x00U);

    __enable_irq();
    __EK_ASM("svc 0");

    __builtin_unreachable();
}

void *ek_arch_stack_init(void *stack_top, void *(*entry)(void *), void *arg, void (*exit)(void))
{
    uintptr_t sp = (uintptr_t)EK_ALIGN_DOWN(stack_top, 8);
    struct cm_stack_frame *frame = (struct cm_stack_frame *)(sp - sizeof(*frame));

    memset(frame, 0, sizeof(*frame));

#    if defined(__ARM_FP) && (__ARM_FP != 0)
    frame->sf_save.exc_return = 0xFFFFFFFDU;
#    endif

    frame->hw_save.r0 = (uint32_t)(uintptr_t)entry;
    frame->hw_save.r1 = (uint32_t)(uintptr_t)arg;
    frame->hw_save.lr = (uint32_t)(uintptr_t)exit;
    frame->hw_save.pc = (uint32_t)(uintptr_t)thread_entry_wrapper;
    frame->hw_save.xpsr = 0x01000000U; // bit24 (Thumb 位) 必须为 1

    return (void *)frame;
}

void ek_arch_switch_yield(void)
{
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
    __DSB();
    __ISB();
}

#endif /* (EKCFG_ARCH == 1) && (EKCFG_OS == 1) */
