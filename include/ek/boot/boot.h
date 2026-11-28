#ifndef EK_BOOT_H
#define EK_BOOT_H

#include "ek/conf_internal.h"

#if EKCFG_BOOT == 1
#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

typedef struct ek_boot_ops ek_boot_ops_t;

struct ek_boot_ops
{
    int (*erase)(uint32_t addr, size_t size);
    int (*program)(uint32_t addr, const void *buf, size_t size);
    int (*read)(uint32_t addr, void *buf, size_t size);
    uint32_t (*crc)(const void *buf, size_t size);
};

/**
 * @brief Bootloader 启动入口函数
 *
 * 当 EKCFG_BOOT == 1 且 EKCFG_BOOT_ROLE == 0 时由启动文件调用，替代 main()。
 * 库内提供弱默认实现，应用可按需覆写。
 */
void ek_boot_main(void);

#    ifdef __cplusplus
}
#    endif

#endif

#endif // EK_BOOT_H
