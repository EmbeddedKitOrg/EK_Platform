/**
 * @file timer.h
 * @brief RTOS 软件定时器接口
 * @author N1netyNine99
 *
 * 基于内核无滴答（Tickless）超时队列实现轻量级单次与周期软件定时器，
 * 支持内核堆分配与调用者静态缓冲区两种创建方式。
 *
 * @note 静态创建的对象在 destroy 后仍占用调用者缓冲区，内核通过内部生命周期标记
 *       拒绝后续访问，避免 use-after-free。
 */

#ifndef EK_OS_TIMER_H
#define EK_OS_TIMER_H

#include "ek/conf_internal.h"

#if EKCFG_OS == 1

#    include "ek/core/def.h"
#    include "ek/core/err.h"
#    include "ek/os/kernel.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 软件定时器对象（不透明句柄）
 */
typedef struct ek_os_timer ek_os_timer_t;

/**
 * @brief 软件定时器到期回调函数类型
 * @param timer 触发回调的定时器句柄
 * @param arg   创建定时器时绑定的用户参数
 */
typedef void (*ek_os_timer_fn_t)(ek_os_timer_t *timer, void *arg);

/** @brief 静态创建软件定时器缓冲区所需的对齐要求（字节，需满足内部 64 位时间戳对齐） */
#    define EK_OS_TIMER_STATIC_ALIGN ((sizeof(void *) > 8U) ? sizeof(void *) : 8U)

/**
 * @brief 静态创建软件定时器所需的最小缓冲区字节数
 *
 * 缓冲区前部预留 EK_OS_TIMER_STATIC_ALIGN 字节的生命周期标记头，
 * 剩余部分容纳控制块。缓冲区起始地址必须按 EK_OS_TIMER_STATIC_ALIGN 对齐。
 */
#    define EK_OS_TIMER_STATIC_BUF_SIZE (sizeof(void *) * 4U + 40U)

/**
 * @brief 声明一个满足对齐与容量要求的静态软件定时器缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_os_timer_create_static()）
 */
#    define EK_OS_TIMER_STATIC_BUF(name) \
        uint8_t name[EK_OS_TIMER_STATIC_BUF_SIZE] __EK_ALIGNED(EK_OS_TIMER_STATIC_ALIGN)

/**
 * @brief 动态创建软件定时器（创建后处于停止状态）
 * @param fn  到期回调函数（在定时器中断上下文执行，不可为 NULL）
 * @param arg 传给回调函数的用户参数
 * @return 成功返回定时器句柄，失败返回 ek_err_ptr(-EPERM / -EINVAL / -ENOMEM)
 *
 * @note 控制块由内核堆分配，使用完毕后需调用 ek_os_timer_destroy() 释放。
 * @note 不允许在中断上下文调用。
 */
ek_os_timer_t *ek_os_timer_create(ek_os_timer_fn_t fn, void *arg);

/**
 * @brief 在调用者提供的缓冲区上静态创建软件定时器（创建后处于停止状态）
 * @param buf  缓冲区起始地址，必须按 EK_OS_TIMER_STATIC_ALIGN 对齐
 * @param size 缓冲区字节数，不得小于 EK_OS_TIMER_STATIC_BUF_SIZE
 * @param fn   到期回调函数（在定时器中断上下文执行，不可为 NULL）
 * @param arg  传给回调函数的用户参数
 * @return 成功返回定时器句柄，失败返回 ek_err_ptr(-EPERM / -EINVAL)
 *
 * @note 缓冲区由调用者持有；destroy 只撤防超时并清除生命周期标记，不会释放缓冲区。
 * @note 不允许在中断上下文调用。
 */
ek_os_timer_t *ek_os_timer_create_static(void *buf, size_t size, ek_os_timer_fn_t fn, void *arg);

/**
 * @brief 销毁软件定时器
 * @param timer 定时器句柄
 *
 * @note 若定时器仍在运行，会先原子撤防超时节点（不会触发到期回调）。
 * @note 动态对象在此释放控制块内存；静态对象只清除生命周期标记。
 * @note 不允许在中断上下文（含定时器回调内）调用。
 */
void ek_os_timer_destroy(ek_os_timer_t *timer);

/**
 * @brief 启动或重启动软件定时器
 * @param timer    定时器句柄
 * @param duration 首次到期延时（内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造；须 >= 0）
 * @param period   周期重载步长（内核时间基计数；0 表示单次触发，> 0 表示周期触发，须 >= 0）
 * @return 0 成功
 * @retval -ENOENT 句柄无效或已销毁
 * @retval -EINVAL duration < 0 或 period < 0
 *
 * @note 若定时器当前已在运行，会先原位撤防再按新的 duration 与 period 重新计时（等价于 restart）。
 * @note 允许在线程上下文、中断上下文及定时器回调自身内调用。
 */
int ek_os_timer_start(ek_os_timer_t *timer, int64_t duration, int64_t period);

/**
 * @brief 停止软件定时器（幂等）
 * @param timer 定时器句柄
 * @return 0 成功（含原本已处于停止状态）
 * @retval -ENOENT 句柄无效或已销毁
 *
 * @note 会撤防底层超时节点并清零周期步长；允许在线程上下文、中断上下文及定时器回调自身内调用。
 */
int ek_os_timer_stop(ek_os_timer_t *timer);

/**
 * @brief 查询软件定时器当前是否处于运行状态
 * @param timer 定时器句柄
 * @return true 正在计时等待到期；false 已停止、句柄无效或已销毁
 *
 * @note 在周期定时器的到期回调中调用返回 true（下一周期已在进入回调前完成续期）；
 *       在单次定时器的到期回调中调用返回 false。
 * @note 允许在线程上下文、中断上下文及定时器回调内调用。
 */
bool ek_os_timer_is_running(const ek_os_timer_t *timer);

/**
 * @brief 查询软件定时器距下一次到期的剩余时间基计数
 * @param timer 定时器句柄
 * @return 剩余时间基计数（可配合 EK_OS_TO_MSEC()/EK_OS_TO_SEC() 换算）；
 *         未运行、已到期或句柄无效时返回 0
 *
 * @note 允许在线程上下文、中断上下文及定时器回调内调用。
 */
uint64_t ek_os_timer_remaining(const ek_os_timer_t *timer);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个软件定时器并自动注册初始化
 * @param handle   定时器句柄变量名（ek_os_timer_t *，初始化后指向静态缓冲区内的控制块）
 * @param fn_cb    到期回调函数（不可为 NULL）
 * @param user_arg 传给回调函数的用户参数
 *
 * @note 缓冲区按 EK_OS_TIMER_STATIC_ALIGN 对齐，大小为 EK_OS_TIMER_STATIC_BUF_SIZE。
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前为 NULL，不可提前使用。
 */
#        define EK_DEFINE_OS_TIMER(handle, fn_cb, user_arg)                                   \
            static union                                                                      \
            {                                                                                 \
                void *ptr_align;                                                              \
                uint64_t u64_align; /* 确保满足 EK_OS_TIMER_STATIC_ALIGN 对齐 */              \
                uint8_t storage[EK_OS_TIMER_STATIC_BUF_SIZE];                                 \
            } handle##_mem;                                                                   \
            ek_os_timer_t *handle;                                                            \
            static int _static_alloc_init_##handle(void)                                      \
            {                                                                                 \
                ek_os_timer_t *tmp = ek_os_timer_create_static(                               \
                    handle##_mem.storage, sizeof(handle##_mem.storage), (fn_cb), (user_arg)); \
                if (ek_is_err(tmp))                                                           \
                {                                                                             \
                    handle = NULL;                                                            \
                    return ek_ptr_err(tmp);                                                   \
                }                                                                             \
                handle = tmp;                                                                 \
                return 0;                                                                     \
            }                                                                                 \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_OS_TIMER, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_OS == 1 */

#endif // EK_OS_TIMER_H
