/**
 * @file arch_boot.c
 * @brief Cortex-M Bootloader 应用镜像跳转实现
 * @author N1netyNine99
 */

#include "cm_priv.h"

#if EKCFG_ARCH == 1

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

#endif /* EKCFG_ARCH == 1 */
