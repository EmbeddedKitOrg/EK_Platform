/**
 * @file arch.c
 * @brief Cortex-M 基础架构原语与向量表管理
 * @author N1netyNine99
 */

#include "cm_priv.h"

#if EKCFG_ARCH == 1

#    include "ek/core/export.h"

#    if EKCFG_ARCH_RAM_VECTOR == 1
extern uint32_t _flash_vtor_start[];
extern uint32_t _flash_vtor_end[];
extern uint32_t _sram_vtor_start[];
extern uint32_t _sram_vtor_end[];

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

bool ek_arch_in_isr(void)
{
    return (__get_IPSR() & 0x1FFU) != 0U;
}

__EK_NO_RETURN void ek_arch_reboot(void)
{
    NVIC_SystemReset();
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
/* 未启用 RAM 向量表重定向时的软件外部中断分发表（由 startup.S 的 ek_irq_dispatch 查表跳转） */
ek_arch_isr_t g_ek_arch_irq_table[EKCFG_ARCH_IRQ_COUNT];

int ek_arch_irq_install(int32_t irq, ek_arch_isr_t handler)
{
    if (!handler) return -EINVAL;
    if (irq < -14 || irq >= EKCFG_ARCH_IRQ_COUNT) return -EINVAL;
    if (irq < 0) return -ENOSYS;

    uint32_t flags = ek_arch_irq_lock();
    g_ek_arch_irq_table[irq] = handler;
    ek_arch_dsb();
    ek_arch_isb();
    ek_arch_irq_unlock(flags);

    return 0;
}
#    endif /* EKCFG_ARCH_RAM_VECTOR == 1 */

#endif /* EKCFG_ARCH == 1 */
