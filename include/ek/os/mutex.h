/**
 * @file mutex.h
 * @brief RTOS 互斥量接口（支持可重入加锁与优先级继承）
 * @author N1netyNine99
 */

#ifndef EK_OS_MUTEX_H
#define EK_OS_MUTEX_H

#include "ek/conf_internal.h"

#if EKCFG_OS == 1

#    include "ek/core/def.h"
#    include "ek/core/err.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 互斥量对象（不透明句柄）
 */
typedef struct ek_os_mutex ek_os_mutex_t;

/** @brief 静态创建互斥量缓冲区所需的对齐要求（字节） */
#    define EK_OS_MUTEX_STATIC_ALIGN (sizeof(void *))

/**
 * @brief 静态创建互斥量所需的最小缓冲区字节数
 *
 * 缓冲区前部会预留 sizeof(void *) 字节的生命周期标记头，
 * 剩余部分容纳控制块。缓冲区起始地址必须按 EK_OS_MUTEX_STATIC_ALIGN 对齐。
 */
#    define EK_OS_MUTEX_STATIC_BUF_SIZE (sizeof(void *) * 6U + 8U)

/**
 * @brief 声明一个满足对齐与容量要求的静态互斥量缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_os_mutex_create_static()）
 */
#    define EK_OS_MUTEX_STATIC_BUF(name) \
        uint8_t name[EK_OS_MUTEX_STATIC_BUF_SIZE] __EK_ALIGNED(EK_OS_MUTEX_STATIC_ALIGN)

/**
 * @brief 动态创建互斥量
 * @return 成功返回互斥量句柄，失败返回 ek_err_ptr(-EPERM / -ENOMEM)
 * @note 不允许在中断上下文调用。
 */
ek_os_mutex_t *ek_os_mutex_create(void);

/**
 * @brief 在调用者提供的缓冲区上创建互斥量
 * @param buf  缓冲区起始地址，必须按 EK_OS_MUTEX_STATIC_ALIGN 对齐
 * @param size 缓冲区字节数，不得小于 EK_OS_MUTEX_STATIC_BUF_SIZE
 * @return 成功返回互斥量句柄，失败返回 ek_err_ptr(-EPERM / -EINVAL)
 * @note 缓冲区由调用者持有；destroy 只清除生命周期标记，不会释放缓冲区。
 * @note 不允许在中断上下文调用。
 */
ek_os_mutex_t *ek_os_mutex_create_static(void *buf, size_t size);

/**
 * @brief 销毁互斥量（唤醒所有阻塞等待者返回 -ECANCELED，并重新计算原持有者的优先级）
 * @param mutex 互斥量句柄
 * @note 不允许在中断上下文调用。
 */
void ek_os_mutex_destroy(ek_os_mutex_t *mutex);

/**
 * @brief 获取互斥量（支持同一线程重入加锁与优先级继承）
 * @param mutex   互斥量句柄
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造）；传 EK_OS_FOREVER 表示永久等待，传 0 表示非阻塞试探
 * @return 0 成功获取，负数错误码失败（-ENOENT/-EPERM/-EAGAIN/-ETIMEDOUT/-EINTR/-ECANCELED/-EOVERFLOW）
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
int ek_os_mutex_lock(ek_os_mutex_t *mutex, int64_t timeout);

/**
 * @brief 非阻塞尝试获取互斥量
 * @param mutex 互斥量句柄
 * @return 0 成功获取，-EAGAIN 锁已被其它线程持有，或其它负数错误码
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
static inline int ek_os_mutex_trylock(ek_os_mutex_t *mutex)
{
    return ek_os_mutex_lock(mutex, 0);
}

/**
 * @brief 释放互斥量（仅持有者可调用；计数归 0 时移交所有权给最高优先级等待者并重算原持有者优先级）
 * @param mutex 互斥量句柄
 * @return 0 成功，负数错误码失败（-ENOENT/-EPERM）
 * @note 不允许在中断上下文调用。
 */
int ek_os_mutex_unlock(ek_os_mutex_t *mutex);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个互斥量并自动注册初始化
 * @param handle 互斥量句柄变量名（ek_os_mutex_t *）
 */
#        define EK_DEFINE_OS_MUTEX(handle)                                                                          \
            static union                                                                                            \
            {                                                                                                       \
                void *align; /* 抬高 union 的对齐到 EK_OS_MUTEX_STATIC_ALIGN */                                     \
                uint8_t storage[EK_OS_MUTEX_STATIC_BUF_SIZE];                                                       \
            } handle##_mem;                                                                                         \
            ek_os_mutex_t *handle;                                                                                  \
            static int _static_alloc_init_##handle(void)                                                            \
            {                                                                                                       \
                ek_os_mutex_t *tmp = ek_os_mutex_create_static(handle##_mem.storage, sizeof(handle##_mem.storage)); \
                if (ek_is_err(tmp))                                                                                 \
                {                                                                                                   \
                    handle = NULL;                                                                                  \
                    return ek_ptr_err(tmp);                                                                         \
                }                                                                                                   \
                handle = tmp;                                                                                       \
                return 0;                                                                                           \
            }                                                                                                       \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_OS_MUTEX, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif

#endif // EK_OS_MUTEX_H
