/**
 * @file os_priv.h
 * @brief RTOS 内核内部数据结构与分层原语声明
 * @author N1netyNine99
 *
 * 汇总内核各子系统（超时、调度、等待队列、线程表、互斥量优先级继承与诊断服务）共享的
 * 私有控制块定义与跨模块内部原语。
 *
 * @note 凡以 `_locked` 结尾的原语均假定调用方已在最外层持有 ek_os_kernel_spin_lock()，
 *       内部不再重复加锁；未注明的普通内部辅助函数则无需预先持锁。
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
/** @brief 同优先级轮转单次时间片长度（内核时间基计数，至少为 1） */
#        define TIMESLICE_TICKS ((uint32_t)EK_MAX(EK_OS_MSEC(EKCFG_OS_KERNEL_TIMESLICE_MS), 1LL))
static_assert(EK_OS_MSEC(EKCFG_OS_KERNEL_TIMESLICE_MS) <= UINT32_MAX,
              "EKCFG_OS_KERNEL_TIMESLICE_MS exceeds uint32_t tick range");
#    endif

#    define OS_TIMEOUT_NONE UINT64_MAX /**< 超时节点未挂入或无限等待哨兵值 */

/** @brief 通用 Tickless 侵入式超时节点前向声明 */
typedef struct os_timeout os_timeout_t;

/** @brief 内核线程控制块（TCB）前向声明 */
typedef struct os_thread os_thread_t;

/**
 * @brief 通用超时到期回调类型
 * @param t   到期的超时节点指针（调用前已自动从链表摘除，并置 deadline = OS_TIMEOUT_NONE、cb = NULL）
 * @param now 本次闹钟中断采样到的 64 位单调时间戳
 *
 * @note 运行于已持有 ek_os_kernel_spin_lock() 且开启硬件同步延迟合并区的内核临界区内，
 *       内部仅可调用 `*_locked` 原语。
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
 *       sched.c 中通过 static_assert 固定该布局。
 * @note sched_link.state_node 与 sched_link.timeout 互斥复用：
 *       READY/SUSPEND 态使用 state_node，BLOCK 态带超时使用 timeout，
 *       离开 BLOCK 态前必先调用 os_timeout_abort_locked() 解除超时挂接。
 */
struct os_thread
{
    struct
    {
        uintptr_t sp; /**< 保存的栈指针，线程切换时由 PendSV 汇编读写（偏移 0） */
#    if EKCFG_OS_TLS == 1
        void *tls; /**< 原生 ELF TLS 数据块基址（偏移 sizeof(uintptr_t)，供上下文切换交给 os_tls_switch） */
#    endif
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
        size_t size; /**< 可用栈字节数（不含 TCB 与 TLS 块） */
    } stack;

#    if EKCFG_OS_TLS == 1
    void *emutls; /**< GCC emutls 线程私有指针表（原生 ELF TLS 工具链下恒为 NULL） */
#    endif

#    if (EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2) || (EKCFG_OS_KERNEL_STATS == 1)
    struct
    {
#        if EKCFG_OS_KERNEL_STATS == 1
        uint64_t run_time; /**< 任务总共运行的时间 */
#        endif

#        if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
        size_t high_water_mark; /**< 历史最大栈深（字节） */
#        endif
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
        uint8_t detached:1; /**< 1 表示已分离，退出后自动由内核回收，无需 join */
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
 * @param ops 硬件时间源与单次闹钟操作表（为 NULL 时仅重置内部延迟同步状态）
 *
 * @note 仅供 ek_os_kernel_start() 在内核启动阶段调用。
 */
void os_timeout_init(const ek_os_timer_ops_t *ops);

/**
 * @brief 初始化单个超时节点为未挂入状态
 * @param t 待初始化的超时节点指针（不可为 NULL）
 */
static inline void os_timeout_node_init(os_timeout_t *t)
{
    ek_list_init(&t->node);
    t->cb = NULL;
    t->deadline = OS_TIMEOUT_NONE;
}

/**
 * @brief 读取当前 64 位单调时间戳
 * @return 当前单调时间戳（单位为内核时间基计数）；未登记时间源时返回 0
 */
uint64_t os_timeout_now(void);

/**
 * @brief 将超时节点按相对时长加入全局 Tickless 超时链表
 * @param t         超时节点指针（若原本已处于激活状态，会先自动摘除再按新时刻重排）
 * @param rel_ticks 相对到期时长（单位为内核时间基计数；< 0 时直接忽略不挂入）
 * @param cb        到期回调函数
 *
 * @note 若新节点抢占队头或替换了原队头，会请求重编硬件比较闹钟（处于延迟同步区内时合并推迟）。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_timeout_add_locked(os_timeout_t *t, int64_t rel_ticks, os_timeout_cb_t cb);

/**
 * @brief 从全局超时链表摘除指定节点（幂等）
 * @param t 超时节点指针
 * @return true 原本处于激活状态并已成功摘除；false 节点为空或原本未挂入
 *
 * @note 若摘除的是原队头节点，会请求重编硬件比较闹钟。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
bool os_timeout_abort_locked(os_timeout_t *t);

/**
 * @brief 判断超时节点当前是否处于激活挂入状态
 * @param t 超时节点指针（不可为 NULL）
 * @return true 已挂入超时链表等待到期；false 未挂入
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
static inline bool os_timeout_is_active_locked(const os_timeout_t *t)
{
    return t->deadline != OS_TIMEOUT_NONE;
}

/**
 * @brief 计算已激活超时节点距到期的剩余时间基计数
 * @param t 超时节点指针
 * @return 距到期的剩余时间基计数；节点为空、未激活、未登记时间源或已到期时返回 0
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
uint64_t os_timeout_remaining_locked(const os_timeout_t *t);

/**
 * @brief 开启硬件闹钟延迟同步区
 *
 * @note 可嵌套（饱和于 UINT8_MAX），用于将同一临界区内的多次超时队列变更合并为单次写硬件寄存器。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()，且必须与 os_timeout_defer_end_locked() 成对调用。
 */
void os_timeout_defer_begin_locked(void);

/**
 * @brief 结束硬件闹钟延迟同步区
 *
 * @note 嵌套深度归零且期间发生过队头变更时，立即执行单次硬件闹钟重编。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_timeout_defer_end_locked(void);

/**
 * @brief 处理硬件定时器比较中断，派发所有已到期回调并重设下一次硬件闹钟
 *
 * @note 内部自行获取 ek_os_kernel_spin_lock() 并开启延迟同步区，调用方无需预先持锁。
 */
void os_timeout_announce_isr(void);

/* ========================================================================
 * 2. 调度器与线程状态机（kernel/sched.c）
 * ======================================================================== */

extern os_thread_t *g_next_thrd; /**< 汇编上下文切换目标线程指针 */
extern os_thread_t *g_cur_thrd; /**< 汇编当前运行线程指针 */

#    if EKCFG_OS_KERNEL_STATS == 1
extern uint64_t g_switch_time; /**< 最近一次上下文切换时刻（内核时间基计数） */
extern uint64_t g_stats_start_time; /**< 调度器启动统计基准时刻（内核时间基计数） */
#    endif

/**
 * @brief 初始化调度器内部结构与时间片定时器
 *
 * @note 幂等保留内核启动前已创建的就绪线程，仅供启动阶段调用。
 */
void os_sched_init(void);

/**
 * @brief 选出首个运行线程并装配初始时间片
 *
 * @note 仅供 ek_os_kernel_start() 在切入首个线程前调用。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_start_first_locked(void);

/**
 * @brief 获取当前正在 CPU 上运行的线程（当前调用栈所属线程）
 * @return 当前运行线程 TCB 指针；调度器尚未启动时返回 NULL
 *
 * @note 始终返回实际运行线程 g_cur_thrd，不会返回尚未经 PendSV 切入的 g_next_thrd。
 */
static inline os_thread_t *os_sched_current_thread(void)
{
    return g_cur_thrd;
}

/**
 * @brief 将线程置为 EK_OS_THREAD_READY 并插入对应优先级就绪队列尾部
 * @param thrd 目标线程 TCB 指针（为 NULL 或已处于 DEAD 态时忽略）
 *
 * @note 会自动解除残留的阻塞超时节点并刷新时间片闹钟，但不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_ready_locked(os_thread_t *thrd);

/**
 * @brief 将线程置为 EK_OS_THREAD_BLOCK 并按需注册阻塞超时
 * @param thrd       目标线程 TCB 指针
 * @param timeout    相对超时时长（内核时间基计数）；>= 0 时挂入超时链表，< 0 表示永久阻塞
 * @param timeout_cb 超时到期回调函数（仅在 timeout >= 0 时生效）
 *
 * @note 仅更新线程调度状态与超时节点，不负责挂入同步对象等待队列，也不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_block_locked(os_thread_t *thrd, int64_t timeout, os_timeout_cb_t timeout_cb);

/**
 * @brief 唤醒处于 EK_OS_THREAD_BLOCK 状态的线程并重新置为就绪
 * @param thrd 目标线程 TCB 指针（非 BLOCK 态时忽略）
 * @param err  写入 thrd->wait_err 的唤醒结果码（0 成功，负 errno 表示超时/打断/取消）
 *
 * @note 会自动撤防阻塞超时节点并插入就绪队列尾部，但不摘除 thrd->wait.node，也不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_unblock_locked(os_thread_t *thrd, int err);

/**
 * @brief 将线程置为 EK_OS_THREAD_SUSPEND 并移入挂起链表
 * @param thrd 目标线程 TCB 指针（已处于 DEAD / UNUSED / SUSPEND 态时忽略）
 *
 * @note 若线程原处于 BLOCK 态，会自动撤防超时并将 wait_err 置为 -EINTR；
 *       调用方需在此前清理其同步对象等待节点。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_suspend_locked(os_thread_t *thrd);

/**
 * @brief 将处于 EK_OS_THREAD_SUSPEND 状态的线程恢复为就绪
 * @param thrd 目标线程 TCB 指针（非 SUSPEND 态时忽略）
 *
 * @note 不触发调度判决；调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_resume_locked(os_thread_t *thrd);

/**
 * @brief 将线程置为 EK_OS_THREAD_DEAD 并从调度队列摘除
 * @param thrd   目标线程 TCB 指针
 * @param retval 保存到 thrd->retval 的退出返回值指针
 *
 * @note 会自动撤防阻塞超时节点并刷新时间片闹钟，但不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_dead_locked(os_thread_t *thrd, void *retval);

/**
 * @brief 修改线程有效调度优先级并同步调整就绪队列与时间片资格
 * @param thrd 目标线程 TCB 指针
 * @param prio 新的有效优先级（数值越小优先级越高，超过 EKCFG_OS_THREAD_MIN_PRIO 时自动截断）
 *
 * @note 仅更新有效优先级 sched.prio（不改 base_prio），不重排同步等待队列，也不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_set_prio_locked(os_thread_t *thrd, uint8_t prio);

/**
 * @brief 执行一次调度判决并在需要切换时置位架构级延迟上下文切换
 *
 * @note 若当前逻辑运行线程仍处于 RUNNING 态且持有调度器锁（sched_lock > 0），不会发生抢占。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_reschedule_locked(void);

/**
 * @brief 当前逻辑运行线程让出 CPU 给同优先级其它就绪线程
 *
 * @note 同优先级无其它就绪竞争者或持有调度器锁时无操作。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_sched_yield_locked(void);

/* ========================================================================
 * 3. 等待队列原语（kernel/waitq.c）
 * ======================================================================== */

/**
 * @brief 将指定线程从所在等待队列摘除并唤醒为就绪态
 * @param thrd 目标阻塞线程 TCB 指针
 * @param err  写入 thrd->wait_err 的唤醒结果码（0 成功或负 errno）
 *
 * @note 不触发调度判决；调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_waitq_wake_thread_locked(os_thread_t *thrd, int err);

/**
 * @brief 将指定线程按当前有效优先级升序（同级 FIFO）插入等待队列
 * @param wait_list 目标等待队列链表头
 * @param thrd      待插入的线程 TCB 指针
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_waitq_enqueue_locked(ek_list_node_t *wait_list, os_thread_t *thrd);

/**
 * @brief 将已在等待队列中的线程按最新有效优先级重新排序
 * @param wait_list 线程当前所在的等待队列链表头
 * @param thrd      有效优先级发生变更的线程 TCB 指针
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_waitq_requeue_locked(ek_list_node_t *wait_list, os_thread_t *thrd);

/**
 * @brief 将当前线程挂入等待队列并阻塞切出，唤醒后返回等待结果
 * @param wait_list 目标等待队列链表头
 * @param timeout   相对超时时长（内核时间基计数；< 0 表示永久等待）
 * @param irq_flags 进入临界区时由 ek_os_kernel_spin_lock() 保存的中断状态
 * @return 0 被正常唤醒；负 errno 表示失败或异常唤醒
 * @retval -EPERM     调度器未启动或当前为空闲线程
 * @retval -ETIMEDOUT 等待超时
 * @retval -EINTR     等待期间被中断或挂起打断
 * @retval -ECANCELED 等待期间同步对象被销毁
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()；本函数内部负责恢复 irq_flags 切出，
 *       线程重新获得 CPU 返回时不再持有锁。
 */
int os_waitq_wait_locked(ek_list_node_t *wait_list, int64_t timeout, uint32_t irq_flags);

/**
 * @brief 从等待队列头部唤醒一个最高优先级等待线程
 * @param wait_list 目标等待队列链表头
 * @param err       写入被唤醒线程 wait_err 的结果码
 * @return true 成功唤醒一个线程；false 等待队列为空
 *
 * @note 不触发调度判决；调用前必须已持 ek_os_kernel_spin_lock()。
 */
bool os_waitq_wake_one_locked(ek_list_node_t *wait_list, int err);

/**
 * @brief 唤醒等待队列中的全部线程
 * @param wait_list 目标等待队列链表头
 * @param err       写入所有被唤醒线程 wait_err 的结果码
 * @return true 至少唤醒了一个线程；false 等待队列为空
 *
 * @note 不触发调度判决；调用前必须已持 ek_os_kernel_spin_lock()。
 */
bool os_waitq_wake_all_locked(ek_list_node_t *wait_list, int err);

/* ========================================================================
 * 4. 线程管理与 TID 表（core/thread.c）
 * ======================================================================== */

/**
 * @brief 线程入口函数自然返回后的内核兜底退出跳板
 *
 * @note 由架构栈初始化时压入返回地址（如 LR），内部直接调用 ek_os_thread_exit(NULL)，永不返回。
 */
void os_thread_exit_trampoline(void);

/**
 * @brief 为线程分配带代数（generation）的 TID 槽位并写入 thrd->tid
 * @param thrd 目标线程 TCB 指针
 * @return 正整数 tid；失败返回负 errno
 * @retval -EINVAL thrd 为空指针
 * @retval -ENOSPC 活动或尚未 join 回收的线程槽位已达 EKCFG_OS_THREADS_MAX 上限
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
int os_thread_alloc_locked(os_thread_t *thrd);

/**
 * @brief 释放指定 TID 占用的线程表槽位
 * @param tid 待回收的线程 ID（越界或代数不匹配时安全忽略）
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_thread_free_locked(int tid);

/**
 * @brief 根据 TID 查找对应的线程控制块
 * @param tid 目标线程 ID
 * @return 匹配的线程 TCB 指针；tid 无效、已回收或代数不匹配时返回 NULL
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
os_thread_t *os_thread_lookup_locked(int tid);

/**
 * @brief 登记内核空闲线程控制块指针
 * @param idle 空闲线程 TCB 指针
 *
 * @note 仅供 ek_os_kernel_start() 在启动阶段调用。
 */
void os_thread_set_idle(os_thread_t *idle);

/**
 * @brief 判断指定线程是否为内核空闲线程
 * @param thrd 待检查的线程 TCB 指针
 * @return true 是空闲线程；false 不是空闲线程或指针为 NULL
 */
bool os_thread_is_idle(const os_thread_t *thrd);

/**
 * @brief 回收已退出且标记为 detached 的线程资源（不可在中断中调用）
 */
void os_thread_reap_detached(void);

/**
 * @brief 线程退出前在自身线程上下文调用的弱钩子（供上层适配层如 POSIX TSD 析构使用）
 */
void os_thread_on_exit_hook(void);

#    if EKCFG_OS_TLS == 1
/**
 * @brief 查询单线程原生 ELF TLS 数据块所需的字节数
 * @return TLS 块大小（字节）；无 .tdata/.tbss 段时返回 0
 */
size_t os_tls_block_size(void);

/**
 * @brief 查询原生 ELF TLS 数据块所需的对齐字节数
 * @return 对齐字节数（2 的幂，至少为 8）
 */
size_t os_tls_block_align(void);

/**
 * @brief 初始化单个线程的原生 ELF TLS 数据块（拷贝 .tdata 初值并清零 .tbss）
 * @param tls_block 目标线程 TLS 块基址（为 NULL 时无操作）
 */
void os_tls_init_block(void *tls_block);

/**
 * @brief 切换当前活跃线程的原生 TLS 基址指针
 * @param tls_block 目标线程 TLS 块基址
 *
 * @note 由架构上下文切换汇编在切入新线程时直接调用，函数签名与符号名不可更改。
 */
void os_tls_switch(void *tls_block);

/**
 * @brief 释放线程运行期按需分配的 GCC emutls 私有数据块（若有）
 * @param emutls_ptr 线程 TCB 中摘出的 emutls 表指针（必须在释放内核自旋锁后调用）
 */
void os_tls_cleanup(void *emutls_ptr);
#    endif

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
 * @param mutex 互斥量句柄
 * @return true 句柄有效；false 为 NULL 或静态对象未初始化/已销毁
 */
bool os_mutex_valid(const ek_os_mutex_t *mutex);

/**
 * @brief 彻底释放互斥量并将所有权直接移交给等待队头线程
 * @param mutex 目标互斥量句柄
 *
 * @note 会同步重算原持有者的有效优先级，但不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()，且确认 mutex->owner == g_cur_thrd。
 */
void os_mutex_release_locked(ek_os_mutex_t *mutex);

/**
 * @brief 按 base_prio 与已持有互斥量等待队头重算线程有效优先级，并向 waiting_lock 链式传播
 * @param thrd 起始重算线程 TCB 指针
 *
 * @note 链式传播深度以 EKCFG_OS_THREADS_MAX 为上限，重排等待队列但不触发调度判决。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_mutex_recalc_prio_locked(os_thread_t *thrd);

/**
 * @brief 线程因超时、挂起或打断取消等锁时，撤回等待节点并重算锁持有者优先级
 * @param thrd 取消等待的线程 TCB 指针（未阻塞在互斥量上时无操作）
 *
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_mutex_on_thread_cancel_wait_locked(os_thread_t *thrd);

/**
 * @brief 线程终止时清理其等待中的互斥量，并强制释放其已持有的所有互斥量
 * @param thrd 即将终止的线程 TCB 指针
 *
 * @note 被强制释放的互斥量会以 -ECANCELED 唤醒各自等待队列中的全部线程。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_mutex_on_thread_dead_locked(os_thread_t *thrd);

/**
 * @brief 将条件变量等待线程原地转移到指定互斥量的等待队列（Wait Morphing）
 * @param thrd  从条件变量等待队列移出的阻塞线程 TCB 指针
 * @param mutex 目标互斥量句柄
 *
 * @note 会解除原条件等待的超时定时器，改绑 waiting_lock 并触发锁持有者优先级继承重算，
 *       避免唤醒后立刻抢锁失败带来的无效上下文切换。
 * @note 调用前必须已持 ek_os_kernel_spin_lock()。
 */
void os_mutex_wait_morph_locked(os_thread_t *thrd, ek_os_mutex_t *mutex);

/* ========================================================================
 * 6. 内核诊断与内置服务（kernel/kernel.c / ipc/workq.c）
 * ======================================================================== */

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0
/**
 * @brief 检查刚切出线程的栈溢出状态与高水位记录
 * @param thrd 刚完成上下文保存的被切出线程 TCB 指针
 *
 * @warning 由 context.S 汇编在 MSP 主栈及关中断上下文直接调用，函数签名与符号名不可更改。
 */
void kernel_stackoverflow_check(os_thread_t *thrd);
#    endif

#    if EKCFG_OS_KERNEL_STATS == 1
/**
 * @brief 结算刚切出线程的本次 CPU 运行时长并更新全局切换时刻
 * @param thrd 刚完成上下文保存的被切出线程 TCB 指针
 *
 * @warning 由 context.S 汇编在 MSP 主栈及关中断上下文直接调用，函数签名与符号名不可更改。
 */
void kernel_thread_time(os_thread_t *thrd);
#    endif

#    if EKCFG_OS_ISR_WORKQ == 1
/**
 * @brief 静态初始化内核内置的 ISR 工作队列及其后台工作线程
 * @return 0 成功（含已初始化）；负 errno 表示创建失败
 *
 * @note 仅供 ek_os_kernel_start() 在启动阶段调用。
 */
int kernel_isr_workq_init(void);
#    endif

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_OS == 1 */

#endif /* EK_OS_PRIV_H */
