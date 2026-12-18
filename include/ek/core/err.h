/**
 * @file err.h
 * @brief 错误指针编码工具与紧凑错误名查询接口
 * @author N1netyNine99
 *
 * 复用标准 <errno.h> 错误码，避免与宿主或工具链 C 库冲突，并提供：
 * - Linux 风格的错误指针编码/解码工具（ek_err_ptr / ek_ptr_err / ek_is_err / ek_is_err_or_null）
 * - 紧凑的错误名查询函数 ek_errname()，替代体积庞大的 libc strerror()，受 EKCFG_ERR_NAME 控制裁剪
 */

#ifndef EK_ERR_H
#define EK_ERR_H

#include "ek/core/def.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @addtogroup ek_core_err
 * @{
 */

/** @brief 错误指针可编码的最大正 errno 绝对值（对应地址空间最高 4 KiB 保留区） */
#define EK_MAX_ERRNO (4095)

/**
 * @brief 将负错误码编码为错误指针
 * @param err 负标准 errno 值（有效范围：[-EK_MAX_ERRNO, -1]，如 -ENOMEM）
 * @return 编码后的错误指针，可用 ek_is_err() 判定并用 ek_ptr_err() 还原
 * @note 类似 Linux 内核的 ERR_PTR()
 */
static inline void *ek_err_ptr(int err)
{
    return (void *)(intptr_t)err;
}

/**
 * @brief 从错误指针中提取负错误码
 * @param ptr 由 ek_err_ptr() 生成的错误指针
 * @return 对应的负错误码（如 -ENOMEM）
 * @note 类似 Linux 内核的 PTR_ERR()，调用前应确保 ek_is_err(ptr) 为 true
 */
static inline int ek_ptr_err(const void *ptr)
{
    return (int)(intptr_t)ptr;
}

/**
 * @brief 判断指针是否为错误指针
 * @param ptr 待检测指针
 * @retval true  ptr 编码了一个 [-EK_MAX_ERRNO, -1] 范围内的错误码
 * @retval false ptr 为 NULL 或普通对象指针
 * @note 类似 Linux 内核的 IS_ERR()
 */
static inline bool ek_is_err(const void *ptr)
{
    return (uintptr_t)ptr >= (uintptr_t)(-(intptr_t)EK_MAX_ERRNO);
}

/**
 * @brief 判断指针是否为 NULL 或错误指针
 * @param ptr 待检测指针
 * @retval true  ptr 为 NULL 或错误指针
 * @retval false ptr 为有效非空对象指针
 * @note 类似 Linux 内核的 IS_ERR_OR_NULL()
 */
static inline bool ek_is_err_or_null(const void *ptr)
{
    return (ptr == NULL) || ek_is_err(ptr);
}

#if EKCFG_ERR_NAME == 1
/**
 * @brief 将标准 errno 数值转换为紧凑错误名字符串（类似 Linux errname）
 * @param err 错误码，支持 0、负错误码（如 -EBUSY）与正错误码（如 EBUSY）
 * @return 静态只读字符串：
 *         - 0 返回 "OK"
 *         - 已知负错误码返回带负号宏名（如 "-EBUSY"）
 *         - 已知正错误码返回不带负号宏名（如 "EBUSY"）
 *         - 未收录错误码返回 "-EUNKNOWN"（负）或 "EUNKNOWN"（正）
 * @note 通过 EKCFG_ERR_NAME 控制开关；关闭时内联返回 ""，零 Flash 占用
 */
const char *ek_errname(int err);
#else
/**
 * @brief 错误名查询裁剪桩（EKCFG_ERR_NAME=0 时恒返回空字符串）
 * @param err 错误码（未使用）
 * @return 空字符串 ""
 */
static inline const char *ek_errname(int err)
{
    __EK_UNUSED(err);
    return "";
}
#endif /* EKCFG_ERR_NAME == 1 */

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* EK_ERR_H */
