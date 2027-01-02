/**
 * @file thread.h
 * @brief RTOS 线程创建与生命周期管理接口
 * @author N1netyNine99
 */

#ifndef EK_OS_THREAD_H
#define EK_OS_THREAD_H

#include "ek/conf_internal.h"

#if EKCFG_OS == 1

#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 线程入口函数类型
 * @param arg 创建线程时传入的用户参数
 * @return 线程返回值指针（通过 ek_os_thread_join 的 retval 出参获取）
 */
typedef void *(*ek_os_thread_fn_t)(void *arg);

/** @brief 线程运行态快照信息前向声明 */
typedef struct ek_os_thread_info ek_os_thread_info_t;

/**
 * @brief 线程状态枚举
 */
enum ek_thread_state
{
    EK_OS_THREAD_UNUSED,
    EK_OS_THREAD_READY,
    EK_OS_THREAD_BLOCK,
    EK_OS_THREAD_SUSPEND,
    EK_OS_THREAD_RUNNING,
    EK_OS_THREAD_DEAD,
};

/**
 * @brief 线程运行态快照信息
 */
struct ek_os_thread_info
{
    int tid; /**< 线程 ID */
    char name[EKCFG_OS_THREAD_NAME_LEN]; /**< 线程名称（以 '\0' 结尾） */
    uint8_t state; /**< 当前调度状态，取值见 enum ek_thread_state */
    uint8_t prio; /**< 当前有效优先级（数值越小优先级越高） */
    uint8_t base_prio; /**< 固有基础优先级（与 prio 不同时说明正处于优先级继承中） */
    size_t stack_size; /**< 可用栈总字节数（不含 TCB） */
#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    size_t stack_used; /**< 历史最大已用栈字节数（高水位线） */
#    endif
#    if EKCFG_OS_KERNEL_STATS == 1
    uint64_t run_time; /**< 累计占用 CPU 时间（内核时间基计数） */
#    endif
};

/**
 * @brief 动态创建线程并加入调度（从内核堆分配栈与 TCB）
 * @param name 线程名称
 * @param fn   线程入口函数
 * @param arg  传入入口函数的参数
 * @param prio 线程优先级（数值越低优先级越高）
 * @param size 栈大小（字节，不得小于 EKCFG_OS_THREAD_MIN_STACK）
 * @return 正整数线程 ID（tid），负数错误码失败
 */
int ek_os_thread_create(const char *name, ek_os_thread_fn_t fn, void *arg, uint8_t prio, size_t size);

/**
 * @brief 静态创建线程并加入调度（使用用户提供的栈缓冲区）
 * @param name  线程名称
 * @param fn    线程入口函数
 * @param arg   传入入口函数的参数
 * @param prio  线程优先级（数值越低优先级越高）
 * @param stack 用户提供的内存缓冲区
 * @param size  缓冲区总字节数（包含 TCB 与栈空间）
 * @return 正整数线程 ID（tid），负数错误码失败
 */
int ek_os_thread_create_static(
    const char *name, ek_os_thread_fn_t fn, void *arg, uint8_t prio, void *stack, size_t size);
/**
 * @brief 挂起指定线程
 * @param tid 目标线程 ID
 * @return 0 成功，负数错误码失败
 */
int ek_os_thread_suspend(int tid);

/**
 * @brief 恢复已挂起的线程
 * @param tid 目标线程 ID
 * @return 0 成功，负数错误码失败
 *
 * @note 允许在中断上下文调用。
 */
int ek_os_thread_resume(int tid);

/**
 * @brief 修改线程的基础优先级（并重新计算有效优先级）
 * @param tid  目标线程 ID
 * @param prio 新优先级（数值越低优先级越高）
 * @return 0 成功，负数错误码失败
 */
int ek_os_thread_set_prio(int tid, uint8_t prio);

/**
 * @brief 查询线程当前的有效优先级
 * @param tid  目标线程 ID，可传 ek_os_kernel_current_tid() 查询自身
 * @param prio 输出当前有效优先级（数值越低优先级越高）
 * @return 0 成功，负数错误码失败（-ESRCH 线程不存在，-EINVAL 出参为空）
 *
 * @note 有效优先级受优先级继承影响：持有互斥量期间可能高于基础优先级，
 *       释锁或锁被销毁后回落到基础优先级。
 */
int ek_os_thread_get_prio(int tid, uint8_t *prio);

/**
 * @brief 等待目标线程结束并回收其栈与 TCB 资源
 * @param tid     目标线程 ID
 * @param timeout 相对超时时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造；传 EK_OS_FOREVER 或 < 0 表示永久等待，0 表示立即试探）
 * @param retval  用于接收子线程返回值的出参指针，不关心可传 NULL
 * @return 0 成功，负数错误码失败（-EDEADLK/-ESRCH/-EINVAL/-EAGAIN/-ETIMEDOUT/-EINTR/-EBUSY/-EPERM）
 */
int ek_os_thread_join(int tid, int64_t timeout, void **retval);

/**
 * @brief 将指定线程标记为分离态（退出后由内核自动回收栈与 TCB，不可再 join）
 * @param tid 目标线程 ID（可为当前线程自身）
 * @return 0 成功，负数错误码失败（-ESRCH/-EINVAL/-EPERM）
 * @note 若目标线程已处于 EK_OS_THREAD_DEAD 态且非当前线程，将立即回收其资源。
 */
int ek_os_thread_detach(int tid);

/**
 * @brief 修改指定线程的名称（超长时按 EKCFG_OS_THREAD_NAME_LEN - 1 截断）
 * @param tid  目标线程 ID
 * @param name 新名称字符串（不可为 NULL）
 * @return 0 成功，负数错误码失败（-EINVAL/-ESRCH）
 */
int ek_os_thread_set_name(int tid, const char *name);

/**
 * @brief 复制指定线程的名称到调用者缓冲区
 * @param tid  目标线程 ID
 * @param buf  输出缓冲区（不可为 NULL）
 * @param size 缓冲区大小（字节，须 > 0）
 * @return 0 成功，负数错误码失败（-EINVAL/-ESRCH/-ERANGE）
 */
int ek_os_thread_get_name(int tid, char *buf, size_t size);

/**
 * @brief 主动结束当前线程并唤醒正在 join 它的线程
 * @param retval 传递给 joiner 的返回值指针
 */
__EK_NO_RETURN void ek_os_thread_exit(void *retval);

/**
 * @brief 主动让出 CPU 给同优先级的其它就绪线程
 * @return 0 成功（含无同级竞争者、直接继续运行的情况），负数错误码失败
 * @retval -EPERM 在中断上下文、空闲线程或持有调度器锁时调用
 *
 * @note 只有同优先级就绪队列中还有其它线程时才真正切换，否则立即返回。
 * @note 更高优先级线程的就绪抢占由调度器自动完成，不依赖本接口。
 */
int ek_os_thread_yield(void);

/**
 * @brief 查询指定线程当前的调度状态
 * @param tid 目标线程 ID，可传 ek_os_kernel_current_tid() 查询自身
 * @return 非负状态值（取值见 enum ek_thread_state），负数错误码失败
 * @retval -ESRCH 线程不存在或已被回收
 *
 * @note 允许在中断上下文调用。
 * @note 线程退出后、被 ek_os_thread_join() 回收前仍可查到 EK_OS_THREAD_DEAD。
 */
int ek_os_thread_state(int tid);

/**
 * @brief 打断处于阻塞态的目标线程，使其从阻塞调用中以 -EINTR 唤醒返回
 * @param tid 目标线程 ID
 * @return 0 成功（含目标未处于阻塞态时的无害返回），负数错误码失败
 * @retval -ESRCH 目标线程不存在或已终止
 * @retval -EPERM 目标为空闲线程
 *
 * @note 允许在线程上下文及中断上下文调用。
 * @note 若目标线程正阻塞在互斥量上，摘除等待节点后会自动重新计算锁持有者的继承优先级。
 * @note 适合用于协作式取消（如 Shell 的 Ctrl+C 软打断）：唤醒目标后由其自行清理资源并退出。
 */
int ek_os_thread_interrupt(int tid);

/**
 * @brief 强制终止指定线程（标记为 EK_OS_THREAD_DEAD 并触发调度）
 * @param tid 目标线程 ID（若为当前线程自身，本调用永不返回）
 * @return 0 成功，负数错误码失败
 * @retval -EPERM 在中断上下文调用，或目标为空闲线程
 * @retval -ESRCH 目标线程不存在或已终止
 * @retval -EBUSY 目标为其他线程且当前正持有调度器锁（保护堆等临界区不被撕裂）
 *
 * @note 被终止线程的退出值置为 (void *)(intptr_t)-ECANCELED，内核会自动释放其持有的所有互斥量
 *       并唤醒等待队列及 joiner，但仍需由调用方执行 ek_os_thread_join() 回收栈与 TCB 槽位。
 * @warning 不会自动回收目标线程动态分配的堆内存、打开的 VFS fd 或创建的子线程；
 *          建议优先通过 ek_os_thread_interrupt() 协作退出，仅将本接口作为兜底强杀手段。
 */
int ek_os_thread_abort(int tid);

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
/**
 * @brief 查询指定线程自创建以来的历史最大栈使用量（高水位线）
 * @param tid   目标线程 ID，可传 ek_os_kernel_current_tid() 查询自身
 * @param used  输出历史最大已用栈字节数（不含 TCB，仅关心 total 可传 NULL）
 * @param total 输出线程可用栈总字节数（仅关心 used 可传 NULL）
 * @return 0 成功，负数错误码失败
 * @retval -EINVAL used 与 total 均为空指针
 * @retval -ESRCH  线程不存在、未启用或已终止
 *
 * @note 仅在 EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2（开启魔数染色）时可用。
 * @note 内部从栈底向上线性扫描未破坏魔数的区域，耗时与栈空闲大小成正比，不建议在中断或硬实时路径调用。
 */
int ek_os_thread_stack_high_water_mark(int tid, size_t *used, size_t *total);
#    endif

/**
 * @brief 使当前线程休眠指定时长
 * @param timeout 休眠时长（单位为内核时间基计数，推荐通过 EK_OS_MSEC()/EK_OS_SEC() 构造；须 >= 0，传 0 直接返回）
 * @return 0 休眠正常到期，负数错误码失败
 * @retval -EINVAL timeout 小于 0
 * @retval -EPERM  在中断上下文、空闲线程或内核未启动时调用
 * @retval -EINTR  休眠期间被 ek_os_thread_interrupt() 或挂起操作打断
 */
int ek_os_thread_sleep(int64_t timeout);

/**
 * @brief 采集当前系统全部线程的运行态快照
 * @param out        输出快照数组（传 NULL 时仅统计并返回当前有效线程总数）
 * @param max_cnt    out 数组最多可容纳的条目数（out 非 NULL 时须 > 0）
 * @param total_time 可选输出：本次采样时刻的调度器统计总时长（内核时间基计数；未启用 EKCFG_OS_KERNEL_STATS 时写 0，可为 NULL）
 * @return 非负整数：out 非 NULL 时为实际写入条目数，out 为 NULL 时为当前有效线程总数；失败返回负 errno
 * @retval -EINVAL out 非 NULL 但 max_cnt == 0
 *
 * @note 线程列表与时间基在同一临界区内原子采样，确保各线程 run_time 与 total_time 对齐于同一时刻。
 * @note 若开启 EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2，会在解锁后逐个刷新各线程的精确魔数高水位，
 *       避免长时间关中断扫描栈内存；因此不建议在中断上下文或硬实时路径中调用。
 */
int ek_os_thread_snapshot(ek_os_thread_info_t *out, size_t max_cnt, uint64_t *total_time);

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
#        define _EK_OS_TCB_SLICE_SIZE sizeof(uint32_t)
#    else
#        define _EK_OS_TCB_SLICE_SIZE (0U)
#    endif

#    if (EKCFG_OS_KERNEL_STATS == 1) && (EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2)
#        define _EK_OS_TCB_DEBUG_SIZE (sizeof(uint64_t) + EK_ALIGN_UP(sizeof(size_t), 8))
#    elif EKCFG_OS_KERNEL_STATS == 1
#        define _EK_OS_TCB_DEBUG_SIZE sizeof(uint64_t)
#    elif EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
#        define _EK_OS_TCB_DEBUG_SIZE sizeof(size_t)
#    else
#        define _EK_OS_TCB_DEBUG_SIZE (0U)
#    endif

#    if EKCFG_OS_TLS == 1
#        define _EK_OS_TCB_TLS_FIELDS_SIZE (sizeof(void *) * 2U)
#        define _EK_OS_TCB_TLS_BLOCK_SIZE  EK_ALIGN_UP(EKCFG_OS_TLS_STATIC_SIZE, 8)
#    else
#        define _EK_OS_TCB_TLS_FIELDS_SIZE (0U)
#        define _EK_OS_TCB_TLS_BLOCK_SIZE  (0U)
#    endif

/** @brief 静态线程缓冲区中内核 TCB 结构体本身占用的预留字节数 */
#    define _EK_OS_TCB_CTRL_SIZE                                                                 \
        EK_ALIGN_UP(sizeof(void *) * 15U + 36U + _EK_OS_TCB_DEBUG_SIZE + _EK_OS_TCB_SLICE_SIZE + \
                        _EK_OS_TCB_TLS_FIELDS_SIZE + (EKCFG_OS_THREAD_NAME_LEN),                 \
                    8)

/** @brief 静态线程缓冲区中为内核 TCB（及开启 EKCFG_OS_TLS 时的静态 TLS 块）预留的总字节数 */
#    define EK_OS_THREAD_TCB_SIZE (_EK_OS_TCB_CTRL_SIZE + _EK_OS_TCB_TLS_BLOCK_SIZE)

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个线程并自动注册初始化
 * @param handle     线程句柄变量名（int，保存分配到的 tid；同时作为线程名）
 * @param fn         线程入口函数
 * @param arg        传入入口函数的参数
 * @param prio       线程优先级（数值越低优先级越高）
 * @param stack_size 线程栈大小（字节，不得小于 EKCFG_OS_THREAD_MIN_STACK）
 */
#        define EK_DEFINE_OS_THREAD(handle, fn, arg, prio, stack_size)                                                \
            int handle = -1;                                                                                          \
            static uint8_t _ek_os_thrd_stk_##handle[EK_ALIGN_UP(stack_size, 8) + EK_OS_THREAD_TCB_SIZE] __EK_ALIGNED( \
                8);                                                                                                   \
            static int _static_alloc_init_##handle(void)                                                              \
            {                                                                                                         \
                int tid = ek_os_thread_create_static(                                                                 \
                    #handle, (fn), (arg), (prio), _ek_os_thrd_stk_##handle, sizeof(_ek_os_thrd_stk_##handle));        \
                if (tid < 0) return tid;                                                                              \
                handle = tid;                                                                                         \
                return 0;                                                                                             \
            }                                                                                                         \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_OS_THREAD, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_OS == 1 */

#endif // EK_OS_THREAD_H
