/**
 * @file arch_stub.c
 * @brief 架构可选扩展接口的弱符号默认桩实现
 * @author N1netyNine99
 *
 * 仅提供可选扩展能力的默认弱实现；具体架构实现对应强符号时链接期自动覆盖。
 * 必选核心原语（irq_lock/unlock、屏障、idle、reboot 等）不在此提供桩，
 * 以便移植新架构遗漏时在链接期尽早暴露。
 */

#include "ek/core/arch.h"

#if EKCFG_ARCH == 1

__EK_WEAK void ek_arch_redirect_vtor(void)
{
}

__EK_WEAK int ek_arch_irq_install(int32_t irq, ek_arch_isr_t handler)
{
    __EK_UNUSED(irq);
    __EK_UNUSED(handler);
    return -ENOSYS;
}

__EK_WEAK int ek_arch_boot_jump(uintptr_t app_addr)
{
    __EK_UNUSED(app_addr);
    return -ENOSYS;
}

__EK_WEAK bool ek_arch_in_isr(void)
{
    return false;
}

__EK_WEAK void ek_arch_coredump_hook(void)
{
}

#endif /* EKCFG_ARCH == 1 */
