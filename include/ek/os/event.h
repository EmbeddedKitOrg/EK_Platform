/**
 * @file event.h
 * @brief RTOS 事件标志组接口
 * @author N1netyNine99
 *
 * 提供 32 位事件标志组（event flags）：支持内核堆分配与调用者缓冲区两种创建方式，
 * 支持按任意位（OR）或全部位（AND）带超时阻塞等待、唤醒时原子清位，
 * 以及增量置位（post）、全量覆盖（set）、按掩码更新（set_masked）和清位（clear），
 * 等待队列按线程优先级升序排列。
 *
 * @note 静态创建的对象在 destroy 后仍占用调用者缓冲区，内核通过内部生命周期标记
 *       拒绝后续访问，避免 use-after-free。
 */

#ifndef EK_OS_EVENT_H
#define EK_OS_EVENT_H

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
 * @brief 事件标志组对象
 */
typedef struct ek_os_event ek_os_event_t;

/**
 * @brief 事件标志组控制块
 */
struct ek_os_event
{
    uint32_t bits; /**< 当前事件位图，bit 0..31 各自表示一个独立事件 */
    ek_list_node_t wait_list; /**< 等待本事件标志组的线程链表，按线程优先级升序 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

/**
 * @brief 静态创建事件标志组所需的最小缓冲区字节数
 *
 * 缓冲区前部会预留一个按 alignof(ek_os_event_t) 对齐的生命周期标记头，
 * 剩余部分容纳控制块。缓冲区起始地址必须按 alignof(ek_os_event_t) 对齐。
 */
#    define EK_OS_EVENT_STATIC_BUF_SIZE (sizeof(ek_os_event_t) + EK_ALIGN_UP(sizeof(uint32_t), alignof(ek_os_event_t)))

/**
 * @brief 声明一个满足对齐与容量要求的静态事件标志组缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_os_event_create_static()）
 */
#    define EK_OS_EVENT_STATIC_BUF(name) uint8_t name[EK_OS_EVENT_STATIC_BUF_SIZE] __EK_ALIGNED(alignof(ek_os_event_t))

/**
 * @brief 动态创建事件标志组
 * @return 成功返回事件标志组句柄，失败返回 ek_err_ptr(-EPERM / -ENOMEM)
 *
 * @note 控制块由内核堆分配，使用完毕后需调用 ek_os_event_destroy() 释放。
 * @note 不允许在中断上下文调用。
 */
ek_os_event_t *ek_os_event_create(void);

/**
 * @brief 在调用者提供的缓冲区上创建事件标志组
 * @param buf  缓冲区起始地址，必须按 alignof(ek_os_event_t) 对齐
 * @param size 缓冲区字节数，不得小于 EK_OS_EVENT_STATIC_BUF_SIZE
 * @return 成功返回事件标志组句柄，失败返回 ek_err_ptr(-EPERM / -EINVAL)
 *
 * @note 缓冲区由调用者持有；destroy 只清除生命周期标记，不会释放缓冲区。
 * @note 不允许在中断上下文调用。
 */
ek_os_event_t *ek_os_event_create_static(void *buf, size_t size);

/**
 * @brief 销毁事件标志组
 * @param e 事件标志组句柄
 *
 * @note 会唤醒所有阻塞等待者，并让它们从等待接口得到 -ECANCELED。
 * @note 动态对象在此释放控制块内存；静态对象只清除生命周期标记。
 * @note 不允许在中断上下文调用；调用前应确保没有其它上下文仍在操作该对象。
 */
void ek_os_event_destroy(ek_os_event_t *e);

/**
 * @brief 等待指定事件位中的任意一位就绪（OR 语义）
 * @param e       事件标志组句柄
 * @param events  期望等待的事件位掩码，不可为 0
 * @param reset   true 表示条件满足时原子清除本次等待的对应事件位（若一次更新同时满足多个阻塞等待者，先全部唤醒再统一清位）；false 表示保留
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造）；传 EK_OS_FOREVER 表示永久等待，传 0 表示不等待
 * @param got     可选输出参数，成功返回时写入本次命中的事件位（bits & events）；可为 NULL
 * @return 0 等待成功
 * @retval -ENOENT    句柄无效或已销毁
 * @retval -EINVAL    events 为 0
 * @retval -EPERM     在中断上下文调用，或需阻塞等待时处于空闲线程/内核未启动状态
 * @retval -EAGAIN    超时为 0 且当前条件未满足
 * @retval -ETIMEDOUT 等待超时
 * @retval -EINTR     等待期间被挂起或中断打断
 * @retval -ECANCELED 等待期间事件标志组被销毁
 *
 * @note 不允许在中断上下文调用。
 */
int ek_os_event_wait(ek_os_event_t *e, uint32_t events, bool reset, int64_t timeout, uint32_t *got);

/**
 * @brief 等待指定事件位全部就绪（AND 语义）
 * @param e       事件标志组句柄
 * @param events  期望等待的事件位掩码，不可为 0
 * @param reset   true 表示条件满足时原子清除本次等待的对应事件位（若一次更新同时满足多个阻塞等待者，先全部唤醒再统一清位）；false 表示保留
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造）；传 EK_OS_FOREVER 表示永久等待，传 0 表示不等待
 * @param got     可选输出参数，成功返回时写入本次命中的事件位（bits & events）；可为 NULL
 * @return 0 等待成功
 * @retval -ENOENT    句柄无效或已销毁
 * @retval -EINVAL    events 为 0
 * @retval -EPERM     在中断上下文调用，或需阻塞等待时处于空闲线程/内核未启动状态
 * @retval -EAGAIN    超时为 0 且当前条件未满足
 * @retval -ETIMEDOUT 等待超时
 * @retval -EINTR     等待期间被挂起或中断打断
 * @retval -ECANCELED 等待期间事件标志组被销毁
 *
 * @note 不允许在中断上下文调用。
 */
int ek_os_event_wait_all(ek_os_event_t *e, uint32_t events, bool reset, int64_t timeout, uint32_t *got);

/**
 * @brief 增量发布事件位（按位或合并）并唤醒所有满足条件的等待者
 * @param e      事件标志组句柄
 * @param events 要置位的事件位掩码
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 *
 * @note 允许在中断上下文调用。
 */
int ek_os_event_post(ek_os_event_t *e, uint32_t events);

/**
 * @brief 全量覆写事件位并唤醒所有满足条件的等待者
 * @param e      事件标志组句柄
 * @param events 新的事件位图值（未置位的位将被清零）
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 *
 * @note 允许在中断上下文调用。
 */
int ek_os_event_set(ek_os_event_t *e, uint32_t events);

/**
 * @brief 按掩码原子更新事件位并唤醒所有满足条件的等待者
 * @param e      事件标志组句柄
 * @param events 目标事件位值（仅 mask 为 1 的位生效）
 * @param mask   允许修改的位掩码（mask 为 0 的位保持不变）
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 *
 * @note 允许在中断上下文调用。
 */
int ek_os_event_set_masked(ek_os_event_t *e, uint32_t events, uint32_t mask);

/**
 * @brief 清除指定的事件位
 * @param e      事件标志组句柄
 * @param events 要清零的事件位掩码
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 *
 * @note 允许在中断上下文调用。
 */
int ek_os_event_clear(ek_os_event_t *e, uint32_t events);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个事件标志组并自动注册初始化
 * @param handle 事件标志组句柄变量名（ek_os_event_t *，初始化后指向静态缓冲区内的控制块）
 *
 * @note 缓冲区按 alignof(ek_os_event_t) 对齐，大小为 EK_OS_EVENT_STATIC_BUF_SIZE。
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前为 NULL，不可提前使用。
 */
#        define EK_DEFINE_OS_EVENT(handle)                                                                          \
            static union                                                                                            \
            {                                                                                                       \
                ek_os_event_t event; /* 抬高 union 的对齐到 alignof(ek_os_event_t) */                               \
                uint8_t storage[EK_OS_EVENT_STATIC_BUF_SIZE];                                                       \
            } handle##_mem;                                                                                         \
            ek_os_event_t *handle;                                                                                  \
            static int _static_alloc_init_##handle(void)                                                            \
            {                                                                                                       \
                ek_os_event_t *tmp = ek_os_event_create_static(handle##_mem.storage, sizeof(handle##_mem.storage)); \
                if (ek_is_err(tmp))                                                                                 \
                {                                                                                                   \
                    handle = NULL;                                                                                  \
                    return ek_ptr_err(tmp);                                                                         \
                }                                                                                                   \
                handle = tmp;                                                                                       \
                return 0;                                                                                           \
            }                                                                                                       \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_OS_EVENT, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_OS == 1 */

#endif // EK_OS_EVENT_H
