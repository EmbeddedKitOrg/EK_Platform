/**
 * @file ek_board.h 模板
 *
 * 使用方法:
 *   1. 将此文件复制到你的项目 include 路径中，命名为 ek_board.h
 *   2. 按芯片手册修改内存区域、栈和最小堆大小
 *   3. 通过 CMake 指定路径：
 *        set(EK_BOARD_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc/ek_board.h"
 *            CACHE FILEPATH "" FORCE)
 *
 * 本文件只提供板级内存参数，不控制 ek_platform 的功能开关。
 * 功能开关放在 ek_conf.h（EKCFG_*），两份配置互不包含。
 */

#ifndef EK_BOARD_H
#define EK_BOARD_H

/* ========================================================================
 * 程序存储器
 * ========================================================================
 *
 * 默认（EKCFG_BOOT=0）使用整片 FLASH：
 *   EKLD_FLASH_ORIGIN / EKLD_FLASH_LENGTH
 *
 * 启用 Bootloader（EKCFG_BOOT=1）时，需改用以下分区宏替换 EKLD_FLASH_*：
 *   #define EKLD_BOOT_ORIGIN   (0x08000000)
 *   #define EKLD_BOOT_LENGTH   (32 * 1024)
 *   #define EKLD_SLOT0_ORIGIN   (0x08008000)
 *   #define EKLD_SLOT0_LENGTH   (480 * 1024)
 *   // 若 SLOT1 位于独立片外 SPI Flash，设 EKLD_SLOT1_EXTERNAL 为 1（不校验与片内地址重叠）
 *   // #define EKLD_SLOT1_EXTERNAL (1)
 *   #define EKLD_SLOT1_ORIGIN   (0x08080000)
 *   #define EKLD_SLOT1_LENGTH   (480 * 1024)
 *   // 可选：App 镜像头大小（字节，默认 0；与 SLOT0 起始相加后须对齐 EKLD_VECTOR_ALIGN）
 *   // #define EKLD_BOOT_HDR_SIZE  (0x200)
 */

#define EKLD_FLASH_ORIGIN (0x08000000)
#define EKLD_FLASH_LENGTH (1024 * 1024)

/* ========================================================================
 * 主 RAM
 * ======================================================================== */

#define EKLD_RAM_ORIGIN (0x20000000)
#define EKLD_RAM_LENGTH (448 * 1024)

/* ========================================================================
 * TCMRAM（可选，LENGTH 为 0 表示没有该区域）
 * ======================================================================== */

#define EKLD_TCMRAM_ORIGIN (0x10000000)
#define EKLD_TCMRAM_LENGTH (64 * 1024)

/* ========================================================================
 * SDRAM0 / SDRAM1（可选，LENGTH 为 0 表示没有该区域）
 * 对应 EXMC SDRAM device0 / device1
 * ======================================================================== */

#define EKLD_SDRAM0_ORIGIN (0xC0000000)
#define EKLD_SDRAM0_LENGTH (32 * 1024 * 1024)

#define EKLD_SDRAM1_ORIGIN (0xD0000000)
#define EKLD_SDRAM1_LENGTH (0)

/* ========================================================================
 * 栈与最小堆
 * ======================================================================== */

#define EKLD_STACK_SIZE    (0x400)
#define EKLD_MIN_HEAP_SIZE (0x200)

#endif /* EK_BOARD_H */
