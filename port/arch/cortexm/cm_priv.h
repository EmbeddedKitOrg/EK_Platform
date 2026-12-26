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

/**
 * @brief Cortex-M 上下文切换软件保存寄存器帧
 */
struct cm_sf_frame
{
#    if defined(__ARM_FP) && (__ARM_FP != 0)
    uint32_t exc_return; /**< 异常返回魔数（bit4 指示是否含扩展浮点帧） */
#    endif
    uint32_t r4; /**< 通用寄存器 R4 */
    uint32_t r5; /**< 通用寄存器 R5 */
    uint32_t r6; /**< 通用寄存器 R6 */
    uint32_t r7; /**< 通用寄存器 R7 */
    uint32_t r8; /**< 通用寄存器 R8 */
    uint32_t r9; /**< 通用寄存器 R9 */
    uint32_t r10; /**< 通用寄存器 R10 */
    uint32_t r11; /**< 通用寄存器 R11 */
};

/**
 * @brief Cortex-M 异常进出硬件自动压栈帧
 */
struct cm_hw_frame
{
    uint32_t r0; /**< 参数/返回值寄存器 R0 */
    uint32_t r1; /**< 参数寄存器 R1 */
    uint32_t r2; /**< 参数寄存器 R2 */
    uint32_t r3; /**< 参数寄存器 R3 */
    uint32_t r12; /**< 暂存寄存器 R12 */
    uint32_t lr; /**< 链接寄存器 LR */
    uint32_t pc; /**< 程序计数器 PC */
    uint32_t xpsr; /**< 程序状态寄存器 xPSR（Thumb 位必须为 1） */
};

/**
 * @brief Cortex-M 线程初始伪造栈帧布局（低地址 sf_save 紧接高地址 hw_save）
 */
struct cm_stack_frame
{
    struct cm_sf_frame sf_save; /**< 软件保存区（PendSV 压栈/弹栈） */
    struct cm_hw_frame hw_save; /**< 硬件自动保存区（异常退出自动弹出） */
};

#endif /* EKCFG_ARCH == 1 */

#endif /* EK_PORT_CM_PRIV_H */
