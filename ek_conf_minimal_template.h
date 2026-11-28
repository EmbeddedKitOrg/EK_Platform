/**
 * @file ek_conf.h 极简模板
 *
 * 使用方法:
 *   1. 将此文件复制到你的项目（或 Bootloader 专用目录）include 路径中，命名为 ek_conf.h
 *   2. 开启 EKCFG_MINIMAL (1) 后，所有可选模块默认关闭，仅按白名单显式开启所需功能
 */

#ifndef EK_CONF_H
#define EK_CONF_H

#define EKCFG_MINIMAL        (1)
#define EKCFG_ARCH_IRQ_COUNT (91)

/* 按需开启所需模块（白名单） */
/* #define EKCFG_BOOT   (1) */
/* #define EKCFG_LOG    (1) */
/* #define EKCFG_EXPORT (1) */

#endif /* EK_CONF_H */
