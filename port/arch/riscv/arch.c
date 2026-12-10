/**
 * @file arch.c
 * @brief 架构相关底层操作实现
 * @author N1netyNine99
 *
 * RISCV 通用架构
 */
#include "ek/core/arch.h"

#if EKCFG_ARCH == 1

void ek_arch_redirect_vtor(void)
{
}

int ek_arch_irq_install(int32_t irq, ek_arch_isr_t handler)
{
    __EK_UNUSED(irq);
    __EK_UNUSED(handler);
    return -ENOSYS;
}

void ek_arch_isb(void)
{
    __EK_ASM("fence.i" :: : "memory");
}

void ek_arch_dsb(void)
{
    __EK_ASM("fence" :: : "memory");
}

void ek_arch_dmb(void)
{
    __EK_ASM("fence rw, rw" :: : "memory");
}

uint32_t ek_arch_irq_lock(void)
{
    uint32_t flags;
    __EK_ASM("csrrci %0, mstatus, 8" : "=r"(flags)::"memory");
    return flags;
}

void ek_arch_irq_unlock(uint32_t flags)
{
    __EK_ASM("csrs mstatus, %0" ::"r"(flags & 8U) : "memory");
}

void ek_arch_idle(void)
{
    __EK_ASM("wfi");
}

int ek_arch_boot_jump(uintptr_t app_addr)
{
    typedef void (*ek_rv_entry_t)(void);

    if (app_addr == 0U || (app_addr & 0x3U) != 0U) return -EINVAL;

    (void)ek_arch_irq_lock();
    __EK_ASM("csrw mie, zero" :: : "memory");
    __EK_ASM("csrw mip, zero" :: : "memory");
    ek_arch_dsb();
    ek_arch_isb();

    ((ek_rv_entry_t)app_addr)();

    while (1)
    {
    }
}

__EK_WEAK __EK_NO_RETURN void ek_arch_reboot(void)
{
    __EK_UNUSED(ek_arch_irq_lock());
    while (1)
    {
        ek_arch_idle();
    }
}

#endif // EKCFG_ARCH == 1
