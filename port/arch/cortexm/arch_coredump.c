/**
 * @file arch_coredump.c
 * @brief Cortex-M 故障现场捕获与 Coredump 输出
 * @author N1netyNine99
 */

#include "cm_priv.h"

#if EKCFG_ARCH == 1

#    if EKCFG_LOG == 1
#        include "ek/core/log.h"
#    endif
#    if defined(EKCFG_RTOS) && (EKCFG_RTOS == 1)
#        include "ek/os/kernel.h"
#    endif

static volatile bool s_in_coredump;

#    if EKCFG_LOG == 1
static const char *_fault_name(uint32_t ipsr)
{
    switch (ipsr)
    {
        case 3U:
            return "HARDFAULT";
        case 4U:
            return "MEMMANAGE";
        case 5U:
            return "BUSFAULT";
        case 6U:
            return "USAGEFAULT";
        default:
            return "FAULT";
    }
}
#    endif

__EK_NO_RETURN void ek_arch_coredump_c(const struct cm_hw_frame *hw, const struct cm_sf_frame *sf, uint32_t exc_return)
{
    __disable_irq();

    if (s_in_coredump)
    {
        for (;;)
        {
        }
    }
    s_in_coredump = true;

#    if EKCFG_LOG == 1
    EK_LOG_FILE_TAG("coredump");

    bool from_psp = (exc_return & 0x4U) != 0U;
    uint32_t ipsr = __get_IPSR();
    uint32_t msp = __get_MSP();
    uint32_t psp = __get_PSP();

    EK_LOG_ERROR("========== %s COREDUMP (IPSR=%" PRIu32 ") ==========", _fault_name(ipsr), ipsr);

#        if defined(EKCFG_RTOS) && (EKCFG_RTOS == 1)
    if (ek_os_kernel_is_running())
    {
        int tid = ek_os_kernel_current_tid();
        const char *name = ek_os_kernel_thread_name(tid);
        EK_LOG_ERROR("Thread: name=%s, tid=%d (EXC_RETURN=0x%08" PRIX32 ", SP=%s)",
                     name ? name : "<unknown>",
                     tid,
                     exc_return,
                     from_psp ? "PSP" : "MSP");
    }
    else
    {
        EK_LOG_ERROR("Mode: pre-kernel (EXC_RETURN=0x%08" PRIX32 ", SP=%s)", exc_return, from_psp ? "PSP" : "MSP");
    }
#        else
    EK_LOG_ERROR("Mode: bare-metal (EXC_RETURN=0x%08" PRIX32 ", SP=%s)", exc_return, from_psp ? "PSP" : "MSP");
#        endif

    if (hw && sf && (((uintptr_t)hw & 0x3U) == 0U))
    {
        uint32_t frame_bytes = ((exc_return & 0x10U) == 0U) ? (26U * 4U) : (8U * 4U);
        uint32_t align_pad = (((hw->xpsr >> 9U) & 1U) != 0U) ? 4U : 0U;
        uint32_t orig_sp = (uint32_t)(uintptr_t)hw + frame_bytes + align_pad;

        EK_LOG_ERROR("R0 =0x%08" PRIX32 " R1 =0x%08" PRIX32 " R2 =0x%08" PRIX32 " R3 =0x%08" PRIX32,
                     hw->r0,
                     hw->r1,
                     hw->r2,
                     hw->r3);
        EK_LOG_ERROR("R4 =0x%08" PRIX32 " R5 =0x%08" PRIX32 " R6 =0x%08" PRIX32 " R7 =0x%08" PRIX32,
                     sf->r4,
                     sf->r5,
                     sf->r6,
                     sf->r7);
        EK_LOG_ERROR("R8 =0x%08" PRIX32 " R9 =0x%08" PRIX32 " R10=0x%08" PRIX32 " R11=0x%08" PRIX32,
                     sf->r8,
                     sf->r9,
                     sf->r10,
                     sf->r11);
        EK_LOG_ERROR("R12=0x%08" PRIX32 " LR =0x%08" PRIX32 " PC =0x%08" PRIX32 " xPSR=0x%08" PRIX32,
                     hw->r12,
                     hw->lr,
                     hw->pc,
                     hw->xpsr);
        EK_LOG_ERROR("SP =0x%08" PRIX32 " MSP=0x%08" PRIX32 " PSP=0x%08" PRIX32, orig_sp, msp, psp);
    }
    else
    {
        EK_LOG_ERROR("Invalid stack frame ptr: hw=0x%08" PRIX32 " MSP=0x%08" PRIX32 " PSP=0x%08" PRIX32,
                     (uint32_t)(uintptr_t)hw,
                     msp,
                     psp);
    }

#        if defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__) || defined(__ARM_ARCH_8M_MAIN__)
    uint32_t cfsr = SCB->CFSR;
    uint32_t hfsr = SCB->HFSR;
    uint32_t dfsr = SCB->DFSR;
    uint32_t afsr = SCB->AFSR;
    uint32_t mmfar = SCB->MMFAR;
    uint32_t bfar = SCB->BFAR;
    bool mmar_valid = (cfsr & SCB_CFSR_MMARVALID_Msk) != 0U;
    bool bfar_valid = (cfsr & SCB_CFSR_BFARVALID_Msk) != 0U;

    EK_LOG_ERROR(
        "CFSR=0x%08" PRIX32 " HFSR=0x%08" PRIX32 " DFSR=0x%08" PRIX32 " AFSR=0x%08" PRIX32, cfsr, hfsr, dfsr, afsr);
    EK_LOG_ERROR("MMFAR=0x%08" PRIX32 "(%s) BFAR=0x%08" PRIX32 "(%s)",
                 mmfar,
                 mmar_valid ? "valid" : "invalid",
                 bfar,
                 bfar_valid ? "valid" : "invalid");
#        endif

    EK_LOG_ERROR("========================================");
#    else
    __EK_UNUSED(hw);
    __EK_UNUSED(sf);
    __EK_UNUSED(exc_return);
#    endif /* EKCFG_LOG == 1 */

    ek_arch_coredump_hook();

    for (;;)
    {
    }
}

#endif /* EKCFG_ARCH == 1 */
