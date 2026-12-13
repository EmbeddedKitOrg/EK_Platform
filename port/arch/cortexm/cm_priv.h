/**
 * @file cm_priv.h
 * @brief Cortex-M 架构移植层内部共享定义
 * @author N1netyNine99
 */

#ifndef EK_PORT_CM_PRIV_H
#define EK_PORT_CM_PRIV_H

#include "ek/core/arch.h"

#if EKCFG_ARCH == 1

#    ifndef EK_SOC_PATH
#        error "EK_SOC_PATH is not set: add ek_soc.h to the project and pass its path via CMake SOC."
#    endif

#    include "ek_soc.h"

struct cm_sf_frame
{
#    if defined(__ARM_FP) && (__ARM_FP != 0)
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
};

struct cm_hw_frame
{
    uint32_t r0;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
    uint32_t r12;
    uint32_t lr;
    uint32_t pc;
    uint32_t xpsr;
};

struct cm_stack_frame
{
    struct cm_sf_frame sf_save;
    struct cm_hw_frame hw_save;
};

#endif /* EKCFG_ARCH == 1 */

#endif /* EK_PORT_CM_PRIV_H */
