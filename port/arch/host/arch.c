/**
 * @file arch.c
 * @brief 架构相关底层操作实现
 * @author N1netyNine99
 *
 * x86 Host 兼容层
 */
#include "ek/core/arch.h"

#if EKCFG_ARCH == 1

void ek_arch_isb(void)
{
    __EK_ASM("" :: : "memory");
}
void ek_arch_dsb(void)
{
    __EK_ASM("" :: : "memory");
}
void ek_arch_dmb(void)
{
    __EK_ASM("" :: : "memory");
}

uint32_t ek_arch_irq_lock(void)
{
    return 0;
}

void ek_arch_irq_unlock(uint32_t flags)
{
    __EK_UNUSED(flags);
}

void ek_arch_idle(void)
{
}

__EK_WEAK __EK_NO_RETURN void ek_arch_reboot(void)
{
    abort();
}

#endif // EKCFG_ARCH == 1
