/**
 * @file os_priv.h
 * @brief RTOS 内核内部数据结构与分层原语声明
 * @author N1netyNine99
 */

#ifndef EK_OS_PRIV_H
#define EK_OS_PRIV_H

#include "ek/conf_internal.h"

#if EKCFG_OS == 1

#    include "ek/os/kernel.h"
#    include "ek/os/thread.h"
#    include "ek/os/mutex.h"
#    include "ek/container/list.h"
#    include "ek/core/arch.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0
#        define EK_OS_STACK_MAGIC_BYTE  (0xA5U) /**< 线程栈染色填充字节魔数 */
#        define EK_OS_STACK_MAGIC_WORD  (0xA5A5A5A5UL) /**< 线程栈底哨兵检测字魔数 */
#        define EK_OS_STACK_GUARD_WORDS (4U) /**< 线程栈底哨兵检查字数（16 字节） */
#    endif

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
#        define TIMESLICE_TICKS ((uint32_t)EK_MAX(EK_OS_MSEC(EKCFG_OS_KERNEL_TIMESLICE_MS), 1LL))
static_assert(EK_OS_MSEC(EKCFG_OS_KERNEL_TIMESLICE_MS) <= UINT32_MAX,
              "EKCFG_OS_KERNEL_TIMESLICE_MS exceeds uint32_t tick range");
#    endif

#    define OS_TIMEOUT_NONE UINT64_MAX /**< 超时节点未挂入或无限等待哨兵值 */

typedef struct os_timeout os_timeout_t;
typedef struct os_thread os_thread_t;

/**
 * @brief 通用超时到期回调类型（运行于关中断的内核临界区内）
 * @param t   到期的超时节点指针（已自动摘除并置 deadline = OS_TIMEOUT_NONE）
 * @param now 本次闹钟中断采样到的 64 位单调时间戳
 */
typedef void (*os_timeout_cb_t)(os_timeout_t *t, uint64_t now);

/**
 * @brief 通用 Tickless 侵入式超时节点
 *
 * @note node 必须位于偏移 0，以便与 os_thread_t 中的 sched_link.state_node 共享互斥空间。
 */
struct os_timeout
{
    ek_list_node_t node; /**< 挂在全局超时链表上的侵入式节点 */
    os_timeout_cb_t cb; /**< 到期回调函数 */
    uint64_t deadline; /**< 绝对到期时刻；OS_TIMEOUT_NONE 表示未挂入 */
};

/**
 * @brief 内核线程控制块（TCB）
 *
 * @note arch.sp 必须是首成员：上下文切换汇编依赖它位于偏移 0，
 *       sched.c 中用 static_assert 固定该布局。
 * @note sched_link.state_node 与 sched_link.timeout 互斥复用：
 *       READY/SUSPEND 态使用 state_node，BLOCK 态带超时使用 timeout，
 *       离开 BLOCK 态前必先调用 os_timeout_abort_locked() 解除超时挂接。
 */
struct os_thread
{
    struct
    {
        uintptr_t sp; /**< 保存的栈指针，线程切换时由 PendSV 汇编读写 */
    } arch;

    union
    {
        ek_list_node_t state_node; /**< 挂在就绪/挂起队列上的侵入式节点 */
        os_timeout_t timeout; /**< 阻塞态挂在全局 Tickless 超时链表上的节点 */
    } sched_link;

    struct
    {
        ek_list_node_t node; /**< 挂在同步对象等待队列上的侵入式节点 */
        void *data; /**< 唤醒直达交接槽（供 fifo/condvar 等原语直接传递指针） */
    } wait;

    struct
    {
        void *waiting_lock; /**< 若阻塞在某把 mutex 上，指向该 mutex（用于 PI 链式传播） */
        ek_list_node_t owned_list; /**< 当前持有的所有 mutex 链表 */
    } lock;

    struct
    {
        void *base; /**< 栈内存起始地址；动态栈为 ek_malloc 返回值，供回收释放 */
        size_t size; /**< 可用栈字节数（不含 TCB） */
    } stack;

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    struct
    {
        size_t high_water_mark; /**< 历史最大栈深（字节） */
    } debug;
#    endif

    ek_os_thread_fn_t fn; /**< 线程入口函数 */
    void *arg; /**< 传给入口函数的参数 */
    void *retval; /**< 线程退出返回值，供 join 取回 */
    ek_list_node_t join_wait; /**< 等待本线程结束的 joiner 队列头 */

    int tid; /**< 线程 ID；销毁后槽位被回收，旧 tid 不再有效 */
    int wait_err; /**< 阻塞唤醒结果：0 成功、-ETIMEDOUT 超时、-EINTR 打断、-ECANCELED 取消 */

    struct
    {
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
        uint32_t time_slice; /**< 当前剩余时间片（内核时间基计数） */
#    endif
        uint8_t state:4; /**< 当前状态，取值见 enum ek_thread_state */
        uint8_t stack_owned:1; /**< 1 表示栈由内核堆分配，回收时需 ek_free；0 表示外部静态栈 */
        uint8_t prio; /**< 当前有效调度优先级，数值越小优先级越高 */
        uint8_t base_prio; /**< 线程固有基础优先级 */
        uint8_t sched_lock; /**< 调度器锁嵌套层数；> 0 时禁止被更高优先级线程抢占 */
    } sched;

    char name[EKCFG_OS_THREAD_NAME_LEN]; /**< 线程名，以 '\0' 结尾 */
};

/* ========================================================================
 * 1. Tickless 超时核心（kernel/timeout.c）
 * ======================================================================== */

/**
 * @brief 初始化超时子系统并登记硬件时间源操作表
 */
void os_timeout_init(const ek_os_timer_ops_t *ops);

/**
 * @brief 初始化单个超时节点为未挂入状态
 */
static inline void os_timeout_node_init(os_timeout_t *t)
{
    ek_list_init(&t->node);
    t->cb = NULL;
    t->deadline = OS_TIMEOUT_NONE;
}

/**
 * @brief 读取当前 64 位单调时间戳（未初始化时间源时返回 0）
 */
uint64_t os_timeout_now(void);

/**
 * @brief 将超时节点按相对时长加入全局 Tickless 超时链表（< 0 表示不挂入）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_timeout_add_locked(os_timeout_t *t, int64_t rel_ticks, os_timeout_cb_t cb);

/**
 * @brief 从全局超时链表摘除指定节点（幂等）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 * @return true 原本处于激活状态并已摘除；false 原本未挂入
 */
bool os_timeout_abort_locked(os_timeout_t *t);

/**
 * @brief 判断超时节点当前是否处于激活挂入状态
 */
static inline bool os_timeout_is_active_locked(const os_timeout_t *t)
{
    return t->deadline != OS_TIMEOUT_NONE;
}

/**
 * @brief 计算已激活超时节点距到期的剩余时间基计数（未激活或已到期返回 0）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
uint64_t os_timeout_remaining_locked(const os_timeout_t *t);

/**
 * @brief 开启硬件闹钟延迟同步区（可嵌套，用于将多次队列变更合并为单次写硬件寄存器）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_timeout_defer_begin_locked(void);

/**
 * @brief 结束硬件闹钟延迟同步区；嵌套归零且有变动时执行单次硬件重编
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_timeout_defer_end_locked(void);

/**
 * @brief 处理定时器比较器中断，派发所有已到期回调并重设下一次硬件闹钟
 */
void os_timeout_announce_isr(void);

/* ========================================================================
 * 2. 调度器与线程状态机（kernel/sched.c）
 * ======================================================================== */

extern os_thread_t *g_next_thrd; /**< 汇编上下文切换目标线程指针 */
extern os_thread_t *g_cur_thrd; /**< 汇编当前运行线程指针 */

/**
 * @brief 初始化调度器内部结构（保留内核启动前已就绪的线程）
 */
void os_sched_init(void);

/**
 * @brief 选出首个运行线程并装配初始时间片，供 ek_os_kernel_start() 启动前调用
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_start_first_locked(void);

/**
 * @brief 获取当前正在 CPU 上运行的线程（当前调用栈所属线程）
 * @note 始终返回实际运行线程 g_cur_thrd，不会返回尚未 PendSV 切入的 g_next_thrd
 */
static inline os_thread_t *os_sched_current_thread(void)
{
    return g_cur_thrd;
}

/**
 * @brief 将线程置为 READY 并插入对应优先级就绪链表尾部
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_ready_locked(os_thread_t *thrd);

/**
 * @brief 将线程置为 BLOCK；若 timeout >= 0 则挂入全局 Tickless 超时链表并注册回调
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_block_locked(os_thread_t *thrd, int64_t timeout, os_timeout_cb_t timeout_cb);

/**
 * @brief 唤醒处于 BLOCK 状态的线程、解除超时、写入结果并重新就绪
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_unblock_locked(os_thread_t *thrd, int err);

/**
 * @brief 将线程置为 SUSPEND（解除超时、摘除队列并移入挂起链表）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_suspend_locked(os_thread_t *thrd);

/**
 * @brief 将处于 SUSPEND 状态的线程恢复为 READY
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_resume_locked(os_thread_t *thrd);

/**
 * @brief 将线程置为 DEAD（保存返回值、解除超时并从调度队列摘除）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_dead_locked(os_thread_t *thrd, void *retval);

/**
 * @brief 修改线程有效调度优先级并同步调整就绪链表与时间片资格
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_set_prio_locked(os_thread_t *thrd, uint8_t prio);

/**
 * @brief 执行一次调度判决并在需要时置位上下文切换
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_reschedule_locked(void);

/**
 * @brief 当前线程让出 CPU 给同优先级其它就绪线程（无同级竞争者时无操作）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_sched_yield_locked(void);

/* ========================================================================
 * 3. 等待队列原语（kernel/waitq.c）
 * ======================================================================== */

/**
 * @brief 将指定线程从所在等待队列摘除并唤醒（不触发调度）
 */
void os_waitq_wake_thread_locked(os_thread_t *thrd, int err);

/**
 * @brief 将指定线程按当前有效优先级升序插入等待队列
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_waitq_enqueue_locked(ek_list_node_t *wait_list, os_thread_t *thrd);

/**
 * @brief 将已在等待队列中的线程按最新有效优先级重新排序
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_waitq_requeue_locked(ek_list_node_t *wait_list, os_thread_t *thrd);

/**
 * @brief 将当前线程挂入等待队列并阻塞，唤醒后返回等待结果
 * @note 调用前必须已持 ek_os_kernel_spin_lock()；本函数负责恢复 irq_flags 并切出
 */
int os_waitq_wait_locked(ek_list_node_t *wait_list, int64_t timeout, uint32_t irq_flags);

/**
 * @brief 从等待队列头部唤醒一个等待线程
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
bool os_waitq_wake_one_locked(ek_list_node_t *wait_list, int err);

/**
 * @brief 唤醒等待队列中的全部线程
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
bool os_waitq_wake_all_locked(ek_list_node_t *wait_list, int err);

/* ========================================================================
 * 4. 线程管理与 TID 表（core/thread.c）
 * ======================================================================== */

/**
 * @brief 线程入口函数返回后的内核兜底退出入口
 */
void os_thread_exit_trampoline(void);

/**
 * @brief 为线程分配带 generation 的 TID 槽位
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
int os_thread_alloc_locked(os_thread_t *thrd);

/**
 * @brief 释放指定 TID 占用的线程表槽位
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_thread_free_locked(int tid);

/**
 * @brief 根据 TID 查找对应的线程控制块
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
os_thread_t *os_thread_lookup_locked(int tid);

/**
 * @brief 登记内核空闲线程控制块指针（仅由 ek_os_kernel_start 调用）
 */
void os_thread_set_idle(os_thread_t *idle);

/**
 * @brief 判断指定线程是否为空闲线程
 */
bool os_thread_is_idle(const os_thread_t *thrd);

/* ========================================================================
 * 5. 互斥量与优先级继承原语（sync/mutex.c）
 * ======================================================================== */

/**
 * @brief 互斥量内部控制块（供 sync/mutex.c 与 sync/condvar.c 共享）
 */
struct ek_os_mutex
{
    os_thread_t *owner; /**< 当前持有者线程指针；NULL 表示未加锁 */
    ek_list_node_t wait_list; /**< 等待本互斥量的线程链表，按线程有效优先级升序 */
    ek_list_node_t owner_node; /**< 挂入持有者线程 lock.owned_list 链表的侵入式节点 */
    uint32_t lock_count; /**< 重入加锁计数；0 表示空闲，同一线程重复 lock 时递增 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

/**
 * @brief 检查互斥量句柄是否有效
 */
bool os_mutex_valid(const ek_os_mutex_t *mutex);

/**
 * @brief 彻底释放互斥量并将所有权移交给等待队头（不触发调度）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()，且确认 mutex->owner == g_cur_thrd
 */
void os_mutex_release_locked(ek_os_mutex_t *mutex);

/**
 * @brief 按 base_prio 与持有锁队头重算线程有效优先级，并向 waiting_lock 链式传播
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_mutex_recalc_prio_locked(os_thread_t *thrd);

/**
 * @brief 线程被挂起、打断或超时取消等锁时，撤回等待并重算锁持有者优先级
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_mutex_on_thread_cancel_wait_locked(os_thread_t *thrd);

/**
 * @brief 线程终止时清理其等待中的锁与已持有的所有锁
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_mutex_on_thread_dead_locked(os_thread_t *thrd);

/**
 * @brief 将条件变量等待线程原地转移到指定互斥量的等待队列（Wait Morphing）
 * @note 调用前必须已持 ek_os_kernel_spin_lock()
 */
void os_mutex_wait_morph_locked(os_thread_t *thrd, ek_os_mutex_t *mutex);

/* ========================================================================
 * 6. 内核诊断与内置服务（kernel/kernel.c / ipc/workq.c）
 * ======================================================================== */

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0
/**
 * @brief 检查刚切出线程的栈溢出状态与高水位记录
 * @note 由 context.S 汇编在 MSP 栈及关中断上下文直接调用，符号名不可更改
 */
void kernel_stackoverflow_check(os_thread_t *thrd);
#    endif

#    if EKCFG_OS_ISR_WORKQ == 1
/**
 * @brief 初始化内核内置 ISR 工作队列（仅由 ek_os_kernel_start 调用）
 */
int kernel_isr_workq_init(void);
#    endif

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_OS == 1 */

#endif /* EK_OS_PRIV_H */
