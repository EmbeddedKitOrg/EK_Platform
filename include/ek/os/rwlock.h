/**
 * @file rwlock.h
 * @brief RTOS 读写锁接口（支持多读者共享、单写者独占与写者优先唤醒）
 * @author N1netyNine99
 */

#ifndef EK_OS_RWLOCK_H
#define EK_OS_RWLOCK_H

#include "ek/conf_internal.h"

#if EKCFG_OS == 1

#    include "ek/core/def.h"
#    include "ek/core/err.h"
#    include "ek/container/list.h"
#    include "ek/os/kernel.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 读写锁对象
 */
typedef struct ek_os_rwlock ek_os_rwlock_t;

/**
 * @brief 读写锁控制块
 */
struct ek_os_rwlock
{
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
    uint32_t r_counters; /**< 当前活跃读锁计数（含刚被唤醒并预分配读权的读者） */
    void *w_owner; /**< 当前写锁持有者线程指针 (os_thread_t *)；NULL 表示无人持写锁 */
    ek_list_node_t w_wait; /**< 等待写锁的线程链表，按线程有效优先级升序 */
    ek_list_node_t r_wait; /**< 等待读锁的线程链表，按线程有效优先级升序 */
};

/**
 * @brief 静态创建读写锁所需的最小缓冲区字节数
 *
 * 缓冲区前部会预留一个按 alignof(ek_os_rwlock_t) 对齐的生命周期标记头，
 * 剩余部分容纳控制块。缓冲区起始地址必须按 alignof(ek_os_rwlock_t) 对齐。
 */
#    define EK_OS_RWLOCK_STATIC_BUF_SIZE \
        (sizeof(ek_os_rwlock_t) + EK_ALIGN_UP(sizeof(uint32_t), alignof(ek_os_rwlock_t)))

/**
 * @brief 声明一个满足对齐与容量要求的静态读写锁缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_os_rwlock_create_static()）
 */
#    define EK_OS_RWLOCK_STATIC_BUF(name) \
        uint8_t name[EK_OS_RWLOCK_STATIC_BUF_SIZE] __EK_ALIGNED(alignof(ek_os_rwlock_t))

/**
 * @brief 动态创建读写锁
 * @return 成功返回读写锁句柄，失败返回 ek_err_ptr(-EPERM / -ENOMEM)
 *
 * @note 控制块由内核堆分配，使用完毕后需调用 ek_os_rwlock_destroy() 释放。
 * @note 不允许在中断上下文调用。
 */
ek_os_rwlock_t *ek_os_rwlock_create(void);

/**
 * @brief 在调用者提供的缓冲区上静态创建读写锁
 * @param buf  缓冲区起始地址，必须按 alignof(ek_os_rwlock_t) 对齐
 * @param size 缓冲区字节数，不得小于 EK_OS_RWLOCK_STATIC_BUF_SIZE
 * @return 成功返回读写锁句柄，失败返回 ek_err_ptr(-EPERM / -EINVAL)
 *
 * @note 缓冲区由调用者持有；destroy 只清除生命周期标记，不会释放缓冲区。
 * @note 不允许在中断上下文调用。
 */
ek_os_rwlock_t *ek_os_rwlock_create_static(void *buf, size_t size);

/**
 * @brief 销毁读写锁
 * @param rwlock 读写锁句柄
 *
 * @note 会唤醒所有阻塞在读/写等待队列中的线程，并让它们得到 -ECANCELED。
 * @note 动态对象在此释放控制块内存；静态对象只清除生命周期标记。
 * @note 不允许在中断上下文调用；调用前应确保没有其它上下文仍在操作该读写锁。
 */
void ek_os_rwlock_destroy(ek_os_rwlock_t *rwlock);

/**
 * @brief 获取写锁（独占访问）
 * @param rwlock  读写锁句柄
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造）；传 EK_OS_FOREVER 表示永久等待，传 0 表示非阻塞试探
 * @return 0 成功获取
 * @retval -ENOENT    句柄无效或已销毁
 * @retval -EPERM     在中断上下文、空闲线程或内核未启动状态调用
 * @retval -EDEADLK   当前线程已持有该写锁
 * @retval -EAGAIN    超时为 0 且锁当前被读锁或写锁占用
 * @retval -ETIMEDOUT 等待超时
 * @retval -EINTR     等待期间被挂起打断
 * @retval -ECANCELED 等待期间读写锁被销毁
 *
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
int ek_os_rwlock_wlock(ek_os_rwlock_t *rwlock, int64_t timeout);

/**
 * @brief 非阻塞尝试获取写锁
 * @param rwlock 读写锁句柄
 * @return 0 成功获取，-EAGAIN 锁已被读/写持有者占用，或其它负数错误码
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
static inline int ek_os_rwlock_trywlock(ek_os_rwlock_t *rwlock)
{
    return ek_os_rwlock_wlock(rwlock, 0);
}

/**
 * @brief 释放写锁（仅写锁持有者可调用；优先唤醒等待写者，否则唤醒全部等待读者）
 * @param rwlock 读写锁句柄
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 * @retval -EPERM  在中断上下文/无效线程上下文调用，或当前线程并非写锁持有者
 *
 * @note 不允许在中断上下文调用。
 */
int ek_os_rwlock_wunlock(ek_os_rwlock_t *rwlock);

/**
 * @brief 获取读锁（共享访问；存在写者持锁或排队等待时阻塞）
 * @param rwlock  读写锁句柄
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造）；传 EK_OS_FOREVER 表示永久等待，传 0 表示非阻塞试探
 * @return 0 成功获取
 * @retval -ENOENT    句柄无效或已销毁
 * @retval -EPERM     在中断上下文、空闲线程或内核未启动状态调用
 * @retval -EDEADLK   当前线程已持有该写锁
 * @retval -EOVERFLOW 读锁计数达到上限 (UINT32_MAX)
 * @retval -EAGAIN    超时为 0 且当前有写者持锁或等待
 * @retval -ETIMEDOUT 等待超时
 * @retval -EINTR     等待期间被挂起打断
 * @retval -ECANCELED 等待期间读写锁被销毁
 *
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
int ek_os_rwlock_rlock(ek_os_rwlock_t *rwlock, int64_t timeout);

/**
 * @brief 非阻塞尝试获取读锁
 * @param rwlock 读写锁句柄
 * @return 0 成功获取，-EAGAIN 当前有写者持锁或排队等待，或其它负数错误码
 * @note 不允许在中断上下文或空闲线程上下文调用。
 */
static inline int ek_os_rwlock_tryrlock(ek_os_rwlock_t *rwlock)
{
    return ek_os_rwlock_rlock(rwlock, 0);
}

/**
 * @brief 释放读锁（最后一个读锁释放时优先唤醒等待写者，若无等待写者则放行等待读者）
 * @param rwlock 读写锁句柄
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 * @retval -EPERM  在中断上下文/无效线程上下文调用，或当前没有活跃读锁
 *
 * @note 读锁按计数追踪，不区分具体读者线程 ID；调用方须确保 ek_os_rwlock_rlock() 与 ek_os_rwlock_runlock() 成对调用。
 * @note 不允许在中断上下文调用。
 */
int ek_os_rwlock_runlock(ek_os_rwlock_t *rwlock);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个读写锁并自动注册初始化
 * @param handle 读写锁句柄变量名（ek_os_rwlock_t *，初始化后指向静态缓冲区内的控制块）
 *
 * @note 缓冲区按 alignof(ek_os_rwlock_t) 对齐，大小为 EK_OS_RWLOCK_STATIC_BUF_SIZE。
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前为 NULL，不可提前使用。
 */
#        define EK_DEFINE_OS_RWLOCK(handle)                                                                           \
            static union                                                                                              \
            {                                                                                                         \
                ek_os_rwlock_t rwlock; /* 抬高 union 的对齐到 alignof(ek_os_rwlock_t) */                              \
                uint8_t storage[EK_OS_RWLOCK_STATIC_BUF_SIZE];                                                        \
            } handle##_mem;                                                                                           \
            ek_os_rwlock_t *handle;                                                                                   \
            static int _static_alloc_init_##handle(void)                                                              \
            {                                                                                                         \
                ek_os_rwlock_t *tmp = ek_os_rwlock_create_static(handle##_mem.storage, sizeof(handle##_mem.storage)); \
                if (ek_is_err(tmp))                                                                                   \
                {                                                                                                     \
                    handle = NULL;                                                                                    \
                    return ek_ptr_err(tmp);                                                                           \
                }                                                                                                     \
                handle = tmp;                                                                                         \
                return 0;                                                                                             \
            }                                                                                                         \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_OS_RWLOCK, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif

#endif // EK_OS_RWLOCK_H
