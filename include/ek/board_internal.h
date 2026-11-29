/**
 * @file board_internal.h
 * @brief EmbeddedKit 内部板级布局入口——链接脚本与板级感知模块均通过此文件获取内存布局
 * @author N1netyNine99
 *
 * 本文件负责：
 *   1. 引入用户配置（conf_internal.h）与用户板级布局（ek_board.h）
 *   2. 填充板级参数的默认值（如 EKLD_VECTOR_ALIGN、EKLD_BOOT_HDR_SIZE）
 *   3. 执行通用与架构专属的内存/分区合法性及对齐校验
 *   4. 根据 EKCFG_BOOT 与 EKCFG_BOOT_ROLE 映射链接脚本的目标代码区域 _EKLD_FLASH_REGION
 *
 * 用户无需直接 include 或修改此文件。
 * 只需在自己的项目中创建 ek_board.h，并通过 CMake BOARD 参数传入路径。
 */

#ifndef EK_BOARD_INTERNAL_H
#define EK_BOARD_INTERNAL_H

#include "ek/conf_internal.h"

/*
 * ========================================================================
 * 引入用户板级布局
 * ========================================================================
 * EK_BOARD_PATH 只做存在性校验；ek_board.h 由 include 路径提供。
 */
#ifndef EK_BOARD_PATH
#    error "EK_BOARD_PATH is not set: add ek_board.h to the project and pass its path via CMake BOARD"
#endif

#include "ek_board.h"

/* .ld.S 显式定义 _EKLD_ARCH_*；C 代码按编译器架构宏自动推断。 */
#if !defined(_EKLD_ARCH_CORTEXM) && !defined(_EKLD_ARCH_RISCV)
#    if defined(__arm__) || defined(__thumb__)
#        define _EKLD_ARCH_CORTEXM (1)
#    elif defined(__riscv)
#        define _EKLD_ARCH_RISCV (1)
#    endif
#endif

/* ========================================================================
 * Bootloader 分区与 Flash 区域校验
 * ======================================================================== */

#if defined(EKCFG_BOOT) && (EKCFG_BOOT != 0) && (EKCFG_BOOT != 1)
#    error "EKCFG_BOOT must be 0 or 1"
#endif

#if defined(EKCFG_BOOT) && (EKCFG_BOOT == 1)
#    ifndef EKCFG_BOOT_ROLE
#        define EKCFG_BOOT_ROLE (0)
#    endif
#    if (EKCFG_BOOT_ROLE != 0) && (EKCFG_BOOT_ROLE != 1)
#        error "EKCFG_BOOT_ROLE must be 0 (BOOT) or 1 (SLOT0)"
#    endif
#    ifndef EKLD_BOOT_HDR_SIZE
#        define EKLD_BOOT_HDR_SIZE (0)
#    endif
#    ifndef EKLD_SLOT1_EXTERNAL
#        define EKLD_SLOT1_EXTERNAL (0)
#    endif
#    if (EKLD_SLOT1_EXTERNAL != 0) && (EKLD_SLOT1_EXTERNAL != 1)
#        error "EKLD_SLOT1_EXTERNAL must be 0 or 1"
#    endif
#    ifndef EKLD_BOOT_ORIGIN
#        error "EKLD_BOOT_ORIGIN is not defined; set EK_BOARD_PATH to your ek_board.h"
#    endif
#    ifndef EKLD_BOOT_LENGTH
#        error "EKLD_BOOT_LENGTH is not defined"
#    endif
#    ifndef EKLD_SLOT0_ORIGIN
#        error "EKLD_SLOT0_ORIGIN is not defined"
#    endif
#    ifndef EKLD_SLOT0_LENGTH
#        error "EKLD_SLOT0_LENGTH is not defined"
#    endif
#    ifndef EKLD_SLOT1_ORIGIN
#        error "EKLD_SLOT1_ORIGIN is not defined"
#    endif
#    ifndef EKLD_SLOT1_LENGTH
#        error "EKLD_SLOT1_LENGTH is not defined"
#    endif

#    if (EKLD_BOOT_LENGTH) <= 0
#        error "EKLD_BOOT_LENGTH must be > 0"
#    endif
#    if (EKLD_SLOT0_LENGTH) <= 0
#        error "EKLD_SLOT0_LENGTH must be > 0"
#    endif
#    if (EKLD_SLOT1_LENGTH) <= 0
#        error "EKLD_SLOT1_LENGTH must be > 0"
#    endif
#    if ((EKLD_BOOT_HDR_SIZE) < 0) || ((EKLD_BOOT_HDR_SIZE) & 3)
#        error "EKLD_BOOT_HDR_SIZE must be >= 0 and 4-byte aligned"
#    endif
#    if (EKLD_BOOT_HDR_SIZE) >= (EKLD_SLOT0_LENGTH)
#        error "EKLD_BOOT_HDR_SIZE must be smaller than EKLD_SLOT0_LENGTH"
#    endif
#    if ((EKLD_BOOT_ORIGIN) & 3) || ((EKLD_BOOT_LENGTH) & 3)
#        error "EKLD_BOOT_ORIGIN must be 4-byte aligned and EKLD_BOOT_LENGTH a multiple of 4"
#    endif
#    if ((EKLD_SLOT0_ORIGIN) & 3) || ((EKLD_SLOT0_LENGTH) & 3)
#        error "EKLD_SLOT0_ORIGIN must be 4-byte aligned and EKLD_SLOT0_LENGTH a multiple of 4"
#    endif
#    if ((EKLD_SLOT1_ORIGIN) & 3) || ((EKLD_SLOT1_LENGTH) & 3)
#        error "EKLD_SLOT1_ORIGIN must be 4-byte aligned and EKLD_SLOT1_LENGTH a multiple of 4"
#    endif
#    if !((((EKLD_BOOT_ORIGIN) + (EKLD_BOOT_LENGTH)) <= (EKLD_SLOT0_ORIGIN)) || \
          (((EKLD_SLOT0_ORIGIN) + (EKLD_SLOT0_LENGTH)) <= (EKLD_BOOT_ORIGIN)))
#        error "BOOT and SLOT0 regions must not overlap"
#    endif
#    if (EKLD_SLOT1_EXTERNAL) == 0
#        if !((((EKLD_BOOT_ORIGIN) + (EKLD_BOOT_LENGTH)) <= (EKLD_SLOT1_ORIGIN)) || \
              (((EKLD_SLOT1_ORIGIN) + (EKLD_SLOT1_LENGTH)) <= (EKLD_BOOT_ORIGIN)))
#            error "BOOT and SLOT1 regions must not overlap"
#        endif
#        if !((((EKLD_SLOT0_ORIGIN) + (EKLD_SLOT0_LENGTH)) <= (EKLD_SLOT1_ORIGIN)) || \
              (((EKLD_SLOT1_ORIGIN) + (EKLD_SLOT1_LENGTH)) <= (EKLD_SLOT0_ORIGIN)))
#            error "SLOT0 and SLOT1 regions must not overlap"
#        endif
#    endif

#    if (EKCFG_BOOT_ROLE) == 1
#        define _EKLD_FLASH_REGION SLOT0
#    else
#        define _EKLD_FLASH_REGION BOOT
#    endif
#else
#    ifndef EKLD_FLASH_ORIGIN
#        error "EKLD_FLASH_ORIGIN is not defined; set EK_BOARD_PATH to your ek_board.h"
#    endif
#    ifndef EKLD_FLASH_LENGTH
#        error "EKLD_FLASH_LENGTH is not defined"
#    endif
#    if (EKLD_FLASH_LENGTH) <= 0
#        error "EKLD_FLASH_LENGTH must be > 0"
#    endif
#    if ((EKLD_FLASH_ORIGIN) & 3) || ((EKLD_FLASH_LENGTH) & 3)
#        error "EKLD_FLASH_ORIGIN must be 4-byte aligned and EKLD_FLASH_LENGTH a multiple of 4"
#    endif
#    define _EKLD_FLASH_REGION FLASH
#endif

/* ========================================================================
 * RAM / 栈 / 最小堆校验
 * ======================================================================== */

#ifndef EKLD_RAM_ORIGIN
#    error "EKLD_RAM_ORIGIN is not defined"
#endif
#ifndef EKLD_RAM_LENGTH
#    error "EKLD_RAM_LENGTH is not defined"
#endif
#ifndef EKLD_STACK_SIZE
#    error "EKLD_STACK_SIZE is not defined"
#endif
#ifndef EKLD_MIN_HEAP_SIZE
#    error "EKLD_MIN_HEAP_SIZE is not defined"
#endif

#if (EKLD_RAM_LENGTH) <= 0
#    error "EKLD_RAM_LENGTH must be > 0"
#endif
#if (EKLD_STACK_SIZE) <= 0
#    error "EKLD_STACK_SIZE must be > 0"
#endif
#if (EKLD_MIN_HEAP_SIZE) < 0
#    error "EKLD_MIN_HEAP_SIZE must be >= 0"
#endif
#if ((EKLD_MIN_HEAP_SIZE) + (EKLD_STACK_SIZE)) > (EKLD_RAM_LENGTH)
#    error "EKLD_MIN_HEAP_SIZE + EKLD_STACK_SIZE must not exceed EKLD_RAM_LENGTH"
#endif

/* ========================================================================
 * 可选存储区域校验（TCMRAM / SDRAM0 / SDRAM1）
 * ======================================================================== */

#if defined(EKLD_TCMRAM_LENGTH) && ((EKLD_TCMRAM_LENGTH) < 0)
#    error "EKLD_TCMRAM_LENGTH must be >= 0"
#endif
#if defined(EKLD_TCMRAM_ORIGIN) && !defined(EKLD_TCMRAM_LENGTH)
#    error "EKLD_TCMRAM_ORIGIN requires EKLD_TCMRAM_LENGTH"
#endif
#if defined(EKLD_TCMRAM_LENGTH) && ((EKLD_TCMRAM_LENGTH) > 0) && !defined(EKLD_TCMRAM_ORIGIN)
#    error "EKLD_TCMRAM_ORIGIN must be defined when EKLD_TCMRAM_LENGTH > 0"
#endif
#if defined(EKLD_TCMRAM_ORIGIN) && ((EKLD_TCMRAM_ORIGIN) & 3)
#    error "EKLD_TCMRAM_ORIGIN must be 4-byte aligned"
#endif

#if defined(EKLD_SDRAM0_LENGTH) && ((EKLD_SDRAM0_LENGTH) < 0)
#    error "EKLD_SDRAM0_LENGTH must be >= 0"
#endif
#if defined(EKLD_SDRAM0_ORIGIN) && !defined(EKLD_SDRAM0_LENGTH)
#    error "EKLD_SDRAM0_ORIGIN requires EKLD_SDRAM0_LENGTH"
#endif
#if defined(EKLD_SDRAM0_LENGTH) && ((EKLD_SDRAM0_LENGTH) > 0) && !defined(EKLD_SDRAM0_ORIGIN)
#    error "EKLD_SDRAM0_ORIGIN must be defined when EKLD_SDRAM0_LENGTH > 0"
#endif
#if defined(EKLD_SDRAM0_ORIGIN) && ((EKLD_SDRAM0_ORIGIN) & 3)
#    error "EKLD_SDRAM0_ORIGIN must be 4-byte aligned"
#endif

#if defined(EKLD_SDRAM1_LENGTH) && ((EKLD_SDRAM1_LENGTH) < 0)
#    error "EKLD_SDRAM1_LENGTH must be >= 0"
#endif
#if defined(EKLD_SDRAM1_ORIGIN) && !defined(EKLD_SDRAM1_LENGTH)
#    error "EKLD_SDRAM1_ORIGIN requires EKLD_SDRAM1_LENGTH"
#endif
#if defined(EKLD_SDRAM1_LENGTH) && ((EKLD_SDRAM1_LENGTH) > 0) && !defined(EKLD_SDRAM1_ORIGIN)
#    error "EKLD_SDRAM1_ORIGIN must be defined when EKLD_SDRAM1_LENGTH > 0"
#endif
#if defined(EKLD_SDRAM1_ORIGIN) && ((EKLD_SDRAM1_ORIGIN) & 3)
#    error "EKLD_SDRAM1_ORIGIN must be 4-byte aligned"
#endif

/* ========================================================================
 * 架构专属校验
 * ======================================================================== */

#if defined(_EKLD_ARCH_CORTEXM) && (_EKLD_ARCH_CORTEXM == 1)
#    ifndef EKLD_VECTOR_ALIGN
#        define EKLD_VECTOR_ALIGN 0x200
#    endif
#    if ((EKLD_VECTOR_ALIGN) <= 0) || (((EKLD_VECTOR_ALIGN) & ((EKLD_VECTOR_ALIGN) - 1)))
#        error "EKLD_VECTOR_ALIGN must be a power of 2 (e.g. 0x80, 0x100, 0x200, 0x400)!"
#    endif
#    if (EKLD_VECTOR_ALIGN) < 0x80
#        error "EKLD_VECTOR_ALIGN must be at least 0x80 for Cortex-M VTOR"
#    endif
#    if ((EKLD_RAM_ORIGIN) & 3) || ((EKLD_RAM_LENGTH) & 3)
#        error "EKLD_RAM_ORIGIN must be 4-byte aligned and EKLD_RAM_LENGTH a multiple of 4"
#    endif
#    if (((EKLD_RAM_ORIGIN) + (EKLD_RAM_LENGTH)) & 7)
#        error "RAM end (_sp) must be 8-byte aligned"
#    endif
#    if defined(EKCFG_BOOT) && (EKCFG_BOOT == 1)
#        if ((EKLD_BOOT_ORIGIN) & ((EKLD_VECTOR_ALIGN) - 1))
#            error "EKLD_BOOT_ORIGIN must be aligned to EKLD_VECTOR_ALIGN"
#        endif
#        if (((EKLD_SLOT0_ORIGIN) + (EKLD_BOOT_HDR_SIZE)) & ((EKLD_VECTOR_ALIGN) - 1))
#            error "EKLD_SLOT0_ORIGIN + EKLD_BOOT_HDR_SIZE must be aligned to EKLD_VECTOR_ALIGN"
#        endif
#        if defined(EKCFG_ARCH) && (EKCFG_ARCH == 1) && defined(EKCFG_ARCH_IRQ_COUNT)
#            if ((EKLD_VECTOR_ALIGN) < (64 + 4 * (EKCFG_ARCH_IRQ_COUNT)))
#                error "EKLD_VECTOR_ALIGN must be >= 64 + 4 * EKCFG_ARCH_IRQ_COUNT"
#            endif
#            if ((EKLD_BOOT_LENGTH) < (64 + 4 * (EKCFG_ARCH_IRQ_COUNT)))
#                error "EKLD_BOOT_LENGTH must be >= 64 + 4 * EKCFG_ARCH_IRQ_COUNT"
#            endif
#            if (((EKLD_SLOT0_LENGTH) - (EKLD_BOOT_HDR_SIZE)) < (64 + 4 * (EKCFG_ARCH_IRQ_COUNT)))
#                error "EKLD_SLOT0_LENGTH - EKLD_BOOT_HDR_SIZE must be >= 64 + 4 * EKCFG_ARCH_IRQ_COUNT"
#            endif
#        endif
#    else
#        if ((EKLD_FLASH_ORIGIN) & ((EKLD_VECTOR_ALIGN) - 1))
#            error "EKLD_FLASH_ORIGIN must be aligned to EKLD_VECTOR_ALIGN"
#        endif
#        if defined(EKCFG_ARCH) && (EKCFG_ARCH == 1) && defined(EKCFG_ARCH_IRQ_COUNT)
#            if ((EKLD_VECTOR_ALIGN) < (64 + 4 * (EKCFG_ARCH_IRQ_COUNT)))
#                error "EKLD_VECTOR_ALIGN must be >= 64 + 4 * EKCFG_ARCH_IRQ_COUNT"
#            endif
#            if ((EKLD_FLASH_LENGTH) < (64 + 4 * (EKCFG_ARCH_IRQ_COUNT)))
#                error "EKLD_FLASH_LENGTH must be >= 64 + 4 * EKCFG_ARCH_IRQ_COUNT"
#            endif
#        endif
#    endif
#elif defined(_EKLD_ARCH_RISCV) && (_EKLD_ARCH_RISCV == 1)
#    if ((EKLD_RAM_ORIGIN) & 7) || ((EKLD_RAM_LENGTH) & 7)
#        error "EKLD_RAM_ORIGIN must be 8-byte aligned and EKLD_RAM_LENGTH a multiple of 8"
#    endif
#    if (((EKLD_RAM_ORIGIN) + (EKLD_RAM_LENGTH)) & 15)
#        error "RAM end (_sp) must be 16-byte aligned"
#    endif
#endif

#endif /* EK_BOARD_INTERNAL_H */
