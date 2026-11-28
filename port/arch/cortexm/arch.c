/**
 * @file arch.c
 * @brief 架构相关底层操作实现
 * @author N1netyNine99
 *
 * ARM 分支提供向量表重定向与中断安装
 */
#include "ek/core/arch.h"

#if EKCFG_ARCH == 1

#    include "ek/core/export.h"

#    if EKCFG_ARCH_RAM_VECTOR == 1
extern uint32_t _flash_vtor_start[];
extern uint32_t _flash_vtor_end[];
extern uint32_t _sram_vtor_start[];
extern uint32_t _sram_vtor_end[];
#    endif

#    ifndef EK_SOC_PATH
#        error "EK_SOC_PATH is not set: add ek_soc.h to the project and pass its path via CMake SOC."
#    endif

#    include "ek_soc.h"

struct cm_stack_frame
{
    struct
    {
#    if defined(__FPU_PRESENT) && (__FPU_PRESENT == 1) && defined(__VFP_FP__) && !defined(__SOFTFP__)
        uint32_t exc_return;
#    endif
        uint32_t r4;
        uint32_t r5;
        uint32_t r6;
        uint32_t r7;
        uint32_t r8;
        uint32_t r9;
        uint32_t r10;
        uint32_t r11;
    } sf_save;

    struct
    {
        uint32_t r0;
        uint32_t r1;
        uint32_t r2;
        uint32_t r3;
        uint32_t r12;
        uint32_t lr;
        uint32_t pc;
        uint32_t xpsr;
    } hw_save;
};

#    if EKCFG_ARCH_RAM_VECTOR == 1
static bool s_vtor_redirected;
#    endif

void ek_arch_isb(void)
{
    __ISB();
}

void ek_arch_dsb(void)
{
    __DSB();
}

void ek_arch_dmb(void)
{
    __DMB();
}

uint32_t ek_arch_irq_lock(void)
{
    uint32_t flags = __get_PRIMASK();
    __disable_irq();
    return flags;
}

void ek_arch_irq_unlock(uint32_t flags)
{
    __set_PRIMASK(flags);
}

void ek_arch_idle(void)
{
    __WFI();
}

#    if EKCFG_ARCH_RAM_VECTOR == 1
void ek_arch_redirect_vtor(void)
{
    if (s_vtor_redirected) return;

    size_t size = (size_t)((uintptr_t)_flash_vtor_end - (uintptr_t)_flash_vtor_start);

    uint32_t flags = ek_arch_irq_lock();
    memcpy(_sram_vtor_start, _flash_vtor_start, size);

    SCB->VTOR = (uintptr_t)_sram_vtor_start;

    ek_arch_dsb();
    ek_arch_isb();

    s_vtor_redirected = true;
    ek_arch_irq_unlock(flags);
}

EK_EXPORT_BOOT(ek_arch_redirect_vtor, EK_EXPORT_ORDER_BOOT_ARCH);

int ek_arch_irq_install(int32_t irq, ek_arch_isr_t handler)
{
    if (handler == NULL) return -EINVAL;
    if (irq < -14 || irq >= EKCFG_ARCH_IRQ_COUNT) return -EINVAL;
    if (SCB->VTOR != (uintptr_t)_sram_vtor_start) return -EAGAIN;

    uint32_t *table = (uint32_t *)(uintptr_t)SCB->VTOR;
    if (table == NULL) return -EINVAL;

    uint32_t flags = ek_arch_irq_lock();
    table[16 + irq] = (uint32_t)(uintptr_t)handler;
    ek_arch_dsb();
    ek_arch_isb();
    ek_arch_irq_unlock(flags);

    return 0;
}
#    else
void ek_arch_redirect_vtor(void)
{
}

int ek_arch_irq_install(int32_t irq, ek_arch_isr_t handler)
{
    __EK_UNUSED(irq);
    __EK_UNUSED(handler);
    return -ENOSYS;
}
#    endif

bool ek_arch_in_isr(void)
{
    return (__get_IPSR() & 0x1FFU) != 0U;
}

__EK_NO_RETURN void ek_arch_sched_start(void)
{
    NVIC_SetPriority(PendSV_IRQn, 0xFFU);
    NVIC_SetPriority(SVCall_IRQn, 0x00U);

    __enable_irq();
    __EK_ASM("svc 0");

    __builtin_unreachable();
}

int ek_arch_boot_jump(uintptr_t app_addr)
{
    if (app_addr == 0U || (app_addr & 0x7FU) != 0U) return -EINVAL;

    const volatile uint32_t *vec = (const volatile uint32_t *)app_addr;
    uint32_t msp = vec[0];
    uint32_t reset_pc = vec[1];

    if (msp == 0U || msp == 0xFFFFFFFFU || (msp & 0x3U) != 0U) return -EINVAL;
    if (reset_pc == 0U || reset_pc == 0xFFFFFFFFU || (reset_pc & 0x1U) == 0U) return -EINVAL;

    __disable_irq();

#    if defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__) || defined(__ARM_ARCH_8M_MAIN__)
    __set_BASEPRI(0U);
#    endif

    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;

    uint32_t reg_count = (uint32_t)(sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]));
    for (uint32_t i = 0U; i < reg_count; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    uint32_t icsr_clr = 0U;
#    ifdef SCB_ICSR_PENDSVCLR_Msk
    icsr_clr |= SCB_ICSR_PENDSVCLR_Msk;
#    endif
#    ifdef SCB_ICSR_PENDSTCLR_Msk
    icsr_clr |= SCB_ICSR_PENDSTCLR_Msk;
#    endif
    if (icsr_clr != 0U)
    {
        SCB->ICSR = icsr_clr;
    }

#    if defined(__FPU_PRESENT) && (__FPU_PRESENT == 1) && defined(__VFP_FP__) && !defined(__SOFTFP__)
    FPU->FPCCR &= ~(FPU_FPCCR_LSPACT_Msk);
#    endif

#    if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanInvalidateDCache();
#    endif
#    if defined(__ICACHE_PRESENT) && (__ICACHE_PRESENT == 1U)
    SCB_InvalidateICache();
#    endif

    // 切回 MSP 并清除特权/FPCA 位，恢复到类似硬件复位的线程执行上下文
    __set_CONTROL(0U);
    __ISB();

#    if !defined(__VTOR_PRESENT) || (__VTOR_PRESENT == 1U)
    SCB->VTOR = (uint32_t)app_addr;
#    endif

    __DSB();
    __ISB();

    // 在同一段汇编里原子切换 MSP 并开中断跳转，避免改完 SP 后读取栈上局部变量
    __EK_ASM("msr msp, %0\n"
             "dsb\n"
             "isb\n"
             "cpsie i\n"
             "bx %1\n" : : "r"(msp),
             "r"(reset_pc) : "memory");

    __builtin_unreachable();
}

__EK_NO_RETURN void ek_arch_reboot(void)
{
    NVIC_SystemReset();
}

#    if defined(EKCFG_RTOS) && (EKCFG_RTOS == 1)

#        include "ek/os/thread.h"

extern void ek_arch_start_first_thread(void);
extern void ek_arch_switch_thread(void);
extern void thread_entry_wrapper(ek_os_thread_fn_t entry, void *arg);

EK_DEFINE_ARCH_IRQ(SVCall_IRQn, ek_arch_start_first_thread);
EK_DEFINE_ARCH_IRQ(PendSV_IRQn, ek_arch_switch_thread);

void *ek_arch_stack_init(void *stack_top, void *(*entry)(void *), void *arg, void (*exit)(void))
{
    uintptr_t sp = (uintptr_t)EK_ALIGN_DOWN(stack_top, 8);
    struct cm_stack_frame *frame = (struct cm_stack_frame *)(sp - sizeof(*frame));

    memset(frame, 0, sizeof(*frame));

#        if defined(__FPU_PRESENT) && (__FPU_PRESENT == 1) && defined(__VFP_FP__) && !defined(__SOFTFP__)
    frame->sf_save.exc_return = 0xFFFFFFFDU;
#        endif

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

#    endif

#endif // EKCFG_ARCH == 1
