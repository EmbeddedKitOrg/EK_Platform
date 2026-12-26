/**
 * @file workq.c
 * @brief RTOS 工作队列与延时工作项实现
 * @author N1netyNine99
 */

#include "ek/os/workq.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/arch.h"
#    include "ek/core/assert.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"
#    include "ek/os/thread.h"
#    include "ek/os/sem.h"

struct ek_os_workq
{
    ek_list_node_t ready_list; /**< 待立即执行的 work 链表（FIFO） */
    ek_list_node_t delay_list; /**< 延时执行的 delay_work 链表（按到期时刻升序） */
    ek_list_node_t worker_wait; /**< 工作线程空转时的阻塞等待队列 */
    ek_list_node_t sync_wait; /**< 同步等待队列（供 cancel_sync 使用） */
    ek_os_work_t *cur_work; /**< 当前正在执行的 work，空闲时为 NULL */
    int worker_tid; /**< 后端工作线程 TID */
    bool mem_owned; /**< true 表示控制块与线程栈由内核堆分配；false 表示位于调用者静态缓冲区 */
    bool stop; /**< 停机标志，置位后拒绝新提交并通知工作线程退出 */
};

#    define MAGIC                 ((uintptr_t)0x57524B51UL)
#    define WORKQ_HDR             ((size_t)_EK_OS_WORKQ_STATIC_HDR_SIZE)
#    define WORKQ_FROM_BUF(buf)   ((ek_os_workq_t *)(uintptr_t)((uintptr_t)(buf) + WORKQ_HDR))
#    define WORKQ_GET_MAGIC(q)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(q) - WORKQ_HDR))
#    define WORKQ_SET_MAGIC(q, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(q) - WORKQ_HDR) = (uintptr_t)(v))

static_assert(WORKQ_HDR + sizeof(ek_os_workq_t) <= _EK_OS_WORKQ_STATIC_CTRL_SIZE,
              "_EK_OS_WORKQ_STATIC_CTRL_SIZE is too small");
static_assert(alignof(ek_os_workq_t) <= EK_OS_WORKQ_STATIC_ALIGN,
              "ek_os_workq_t alignment exceeds EK_OS_WORKQ_STATIC_ALIGN");

static void *_workq_thread(void *arg)
{
    ek_os_workq_t *q = (ek_os_workq_t *)arg;
    ek_assert(q != NULL);

    for (;;)
    {
        uint32_t flags = ek_os_kernel_spin_lock();
        uint64_t now = 0ULL;

        // 将所有已到期的延时工作项按序搬运到就绪队列
        if (!ek_list_is_empty(&q->delay_list))
        {
            now = os_timeout_now();
            ek_list_node_t *pnode = NULL;
            ek_list_node_t *temp_node = NULL;

            ek_list_foreach_safe(pnode, temp_node, &q->delay_list)
            {
                ek_os_work_t *base = EK_CONTAINER_OF(pnode, ek_os_work_t, node);
                ek_os_work_delay_t *dwork = EK_CONTAINER_OF(base, ek_os_work_delay_t, work);

                if (dwork->deadline > now) break;

                ek_list_remove(pnode);
                base->flag = (uint8_t)((base->flag & ~EK_OS_WORK_DELAYED) | EK_OS_WORK_PENDING);
                ek_list_insert_tail(&q->ready_list, pnode);
            }
        }

        if (!ek_list_is_empty(&q->ready_list))
        {
            ek_list_node_t *node = ek_list_pop_first(&q->ready_list);
            ek_os_work_t *work = EK_CONTAINER_OF(node, ek_os_work_t, node);
            ek_assert(work != NULL);

            q->cur_work = work;
            // 不往 work->flag 写入 RUNNING 位且保留 work->q：
            // 运行态由 q->cur_work == work 判定，避免回调自释放后 fn() 返回再次解引用 work
            // 同时便于 cancel_sync 通过 work->q 找到队列
            work->flag &= ~EK_OS_WORK_PENDING;

            ek_os_kernel_spin_unlock(flags);

            work->fn(work);

            flags = ek_os_kernel_spin_lock();
            q->cur_work = NULL;

            if (os_waitq_wake_all_locked(&q->sync_wait, 0))
            {
                os_sched_reschedule_locked();
            }

            ek_os_kernel_spin_unlock(flags);
            continue;
        }

        if (q->stop)
        {
            ek_os_kernel_spin_unlock(flags);
            break;
        }

        int64_t timeout = EK_OS_FOREVER;
        if (!ek_list_is_empty(&q->delay_list))
        {
            ek_os_work_t *base = EK_CONTAINER_OF(ek_list_get_first(&q->delay_list), ek_os_work_t, node);
            ek_os_work_delay_t *head = EK_CONTAINER_OF(base, ek_os_work_delay_t, work);
            uint64_t rem = (head->deadline > now) ? (head->deadline - now) : 0ULL;
            timeout = (rem > (uint64_t)INT64_MAX) ? INT64_MAX : (int64_t)rem;
        }

        __EK_UNUSED(os_waitq_wait_locked(&q->worker_wait, timeout, flags));
    }

    return NULL;
}

static void _setup_workq(ek_os_workq_t *q, bool mem_owned)
{
    ek_list_init(&q->ready_list);
    ek_list_init(&q->delay_list);
    ek_list_init(&q->worker_wait);
    ek_list_init(&q->sync_wait);
    q->cur_work = NULL;
    q->worker_tid = -1;
    q->mem_owned = mem_owned;
    q->stop = false;
}

ek_os_workq_t *ek_os_workq_create(const char *name, uint8_t prio, size_t stack_size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!name || stack_size < EKCFG_OS_THREAD_MIN_STACK) return ek_err_ptr(-EINVAL);

    ek_os_workq_t *q = ek_malloc(sizeof(*q));
    if (!q) return ek_err_ptr(-ENOMEM);

    _setup_workq(q, true);

    int tid = ek_os_thread_create(name, _workq_thread, q, prio, stack_size);
    if (tid <= 0)
    {
        ek_free(q);
        return ek_err_ptr(tid < 0 ? tid : -ENOMEM);
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    q->worker_tid = tid;
    ek_os_kernel_spin_unlock(flags);

    return q;
}

ek_os_workq_t *ek_os_workq_create_static(void *buf, size_t size, const char *name, uint8_t prio)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || !name) return ek_err_ptr(-EINVAL);
    if (size < EK_OS_WORKQ_STATIC_BUF_SIZE(EKCFG_OS_THREAD_MIN_STACK)) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_WORKQ_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_workq_t *q = WORKQ_FROM_BUF(buf);
    _setup_workq(q, false);

    // 必须在创建工作线程前写入魔数，防止高优先级工作线程立即抢占时校验失效
    WORKQ_SET_MAGIC(q, MAGIC);

    void *thrd_buf = (void *)((uintptr_t)buf + _EK_OS_WORKQ_STATIC_CTRL_SIZE);
    size_t thrd_size = size - _EK_OS_WORKQ_STATIC_CTRL_SIZE;

    int tid = ek_os_thread_create_static(name, _workq_thread, q, prio, thrd_buf, thrd_size);
    if (tid <= 0)
    {
        WORKQ_SET_MAGIC(q, 0U);
        return ek_err_ptr(tid < 0 ? tid : -ENOMEM);
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    q->worker_tid = tid;
    ek_os_kernel_spin_unlock(flags);

    return q;
}

static inline bool _workq_valid(const ek_os_workq_t *q)
{
    if (ek_is_err_or_null(q)) return false;
    if (q->mem_owned) return true;
    return WORKQ_GET_MAGIC(q) == MAGIC;
}

void ek_os_workq_destroy(ek_os_workq_t *q)
{
    if (ek_arch_in_isr()) return;
    if (!_workq_valid(q)) return;

    uint32_t flags = ek_os_kernel_spin_lock();

    if (q->stop || (q->worker_tid > 0 && ek_os_kernel_current_tid() == q->worker_tid))
    {
        ek_os_kernel_spin_unlock(flags);
        return;
    }

    q->stop = true;
    int tid = q->worker_tid;
    bool owned = q->mem_owned;

    if (os_waitq_wake_one_locked(&q->worker_wait, 0))
    {
        os_sched_reschedule_locked();
    }

    ek_os_kernel_spin_unlock(flags);

    // 同步等待工作线程退出，由内核回收其栈内存与线程表槽位
    if (tid > 0) ek_os_thread_join(tid, EK_OS_FOREVER, NULL);

    flags = ek_os_kernel_spin_lock();
    q->worker_tid = -1;

    ek_list_node_t *pos = NULL;
    ek_list_node_t *n = NULL;
    ek_list_foreach_safe(pos, n, &q->delay_list)
    {
        ek_os_work_t *work = EK_CONTAINER_OF(pos, ek_os_work_t, node);
        ek_list_remove(pos);
        work->flag &= ~EK_OS_WORK_DELAYED;
        work->q = NULL;
    }

    if (os_waitq_wake_all_locked(&q->sync_wait, -ECANCELED))
    {
        os_sched_reschedule_locked();
    }

    if (!owned) WORKQ_SET_MAGIC(q, 0U);
    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(q);
}

int ek_os_work_init(ek_os_work_t *w, ek_os_work_fn_t fn)
{
    if (!w) return -ENOENT;
    if (!fn) return -EINVAL;

    w->fn = fn;
    ek_list_init(&w->node);
    w->flag = 0;
    w->q = NULL;

    return 0;
}

int ek_os_work_delay_init(ek_os_work_delay_t *w, ek_os_work_fn_t fn)
{
    if (!w) return -ENOENT;
    if (!fn) return -EINVAL;

    w->work.fn = fn;
    ek_list_init(&w->work.node);
    w->work.flag = 0;
    w->work.q = NULL;
    w->deadline = 0ULL;

    return 0;
}

int ek_os_work_state(const ek_os_work_t *w)
{
    if (!w) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    uint8_t state = w->flag;
    ek_os_workq_t *q = w->q;
    if (q && _workq_valid(q) && q->cur_work == w) state |= EK_OS_WORK_RUNNING;

    ek_os_kernel_spin_unlock(flags);

    return (int)state;
}

static inline int _workq_ready_locked(const ek_os_workq_t *wq)
{
    if (!_workq_valid(wq)) return -ENOENT;
    if (wq->stop) return -ECANCELED;

    const os_thread_t *thrd = os_thread_lookup_locked(wq->worker_tid);
    if (!thrd) return -ENOENT;
    if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_SUSPEND)
    {
        return -EPERM;
    }

    return 0;
}

static inline void _submit_locked(ek_os_workq_t *wq, ek_os_work_t *w)
{
    w->flag |= EK_OS_WORK_PENDING;
    w->q = wq;
    ek_list_insert_tail(&wq->ready_list, &w->node);

    if (os_waitq_wake_one_locked(&wq->worker_wait, 0))
    {
        os_sched_reschedule_locked();
    }
}

static inline void _delay_insert_locked(ek_os_workq_t *wq, ek_os_work_delay_t *w, int64_t delay)
{
    uint64_t now = os_timeout_now();
    uint64_t rel = (uint64_t)delay;
    uint64_t ddl = (rel > UINT64_MAX - now) ? UINT64_MAX : (now + rel);

    ek_list_node_t *pnode = NULL;
    ek_list_foreach(pnode, &wq->delay_list)
    {
        ek_os_work_t *base = EK_CONTAINER_OF(pnode, ek_os_work_t, node);
        ek_os_work_delay_t *dwork = EK_CONTAINER_OF(base, ek_os_work_delay_t, work);

        if (ddl < dwork->deadline) break;
    }

    w->deadline = ddl;
    w->work.flag |= EK_OS_WORK_DELAYED;
    w->work.q = wq;
    ek_list_insert_before(pnode, &w->work.node);

    // 新节点抢占了延时队头时，唤醒睡眠中的工作线程重算最近超时
    if (ek_list_get_first(&wq->delay_list) == &w->work.node)
    {
        if (os_waitq_wake_one_locked(&wq->worker_wait, 0))
        {
            os_sched_reschedule_locked();
        }
    }
}

int ek_os_workq_submit(ek_os_workq_t *wq, ek_os_work_t *w)
{
    if (!wq || !w) return -ENOENT;
    if (!w->fn) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _workq_ready_locked(wq);
    if (err < 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    if (w->flag & (EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED | EK_OS_WORK_CANCELING))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    _submit_locked(wq, w);

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_workq_schedule(ek_os_workq_t *wq, ek_os_work_delay_t *w, int64_t delay)
{
    if (!wq || !w) return -ENOENT;
    if (!w->work.fn) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _workq_ready_locked(wq);
    if (err < 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    if (w->work.flag & (EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED | EK_OS_WORK_CANCELING))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    if (delay <= 0) _submit_locked(wq, &w->work);
    else _delay_insert_locked(wq, w, delay);

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_workq_reschedule(ek_os_workq_t *wq, ek_os_work_delay_t *w, int64_t delay)
{
    if (!wq || !w) return -ENOENT;
    if (!w->work.fn) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _workq_ready_locked(wq);
    if (err < 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    if (w->work.flag & (EK_OS_WORK_PENDING | EK_OS_WORK_CANCELING))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    if (w->work.flag & EK_OS_WORK_DELAYED)
    {
        if (w->work.q != wq)
        {
            ek_os_kernel_spin_unlock(flags);
            return -EINVAL;
        }
        ek_list_remove(&w->work.node);
        w->work.flag &= ~EK_OS_WORK_DELAYED;
    }

    if (delay <= 0) _submit_locked(wq, &w->work);
    else _delay_insert_locked(wq, w, delay);

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_workq_cancel(ek_os_work_t *w)
{
    if (!w) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    ek_os_workq_t *q = w->q;
    if (!q || !_workq_valid(q))
    {
        ek_os_kernel_spin_unlock(flags);
        return -ENOENT;
    }

    if ((w->flag & EK_OS_WORK_CANCELING) || q->cur_work == w)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    if (w->flag & (EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED))
    {
        ek_list_remove(&w->node);
        w->flag &= ~(EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED);
    }
    w->q = NULL;

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_workq_cancel_sync(ek_os_work_t *w, int64_t timeout)
{
    if (!w) return -ENOENT;
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();

    const os_thread_t *thrd = os_sched_current_thread();
    if (!thrd || os_thread_is_idle(thrd))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (w->flag & EK_OS_WORK_CANCELING)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    ek_os_workq_t *q = w->q;
    if (!q || !_workq_valid(q))
    {
        ek_os_kernel_spin_unlock(flags);
        return -ENOENT;
    }

    if (ek_os_kernel_current_tid() == q->worker_tid)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EDEADLK;
    }

    if (w->flag & (EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED))
    {
        ek_list_remove(&w->node);
        w->flag &= ~(EK_OS_WORK_PENDING | EK_OS_WORK_DELAYED);
        w->q = NULL;

        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (q->cur_work != w)
    {
        w->q = NULL;
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    w->flag |= EK_OS_WORK_CANCELING;
    int err = os_waitq_wait_locked(&q->sync_wait, timeout, flags);

    flags = ek_os_kernel_spin_lock();
    w->flag &= ~EK_OS_WORK_CANCELING;
    // 队列销毁唤醒时，原队列对象可能已释放，解绑所属指针
    if (err == -ECANCELED)
    {
        w->q = NULL;
    }
    ek_os_kernel_spin_unlock(flags);

    return err;
}

struct fence_work
{
    ek_os_work_t w;
    ek_os_sem_t *sem;
};

static void _fence_work(ek_os_work_t *work)
{
    struct fence_work *f = EK_CONTAINER_OF(work, struct fence_work, w);
    ek_os_sem_give(f->sem);
}

int ek_os_workq_flush(ek_os_workq_t *wq, int64_t timeout)
{
    if (!wq) return -ENOENT;
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _workq_ready_locked(wq);
    if (err < 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    const os_thread_t *thrd = os_sched_current_thread();
    if (!thrd || os_thread_is_idle(thrd))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (ek_os_kernel_current_tid() == wq->worker_tid)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EDEADLK;
    }

    if (!timeout)
    {
        bool empty = ek_list_is_empty(&wq->ready_list) && !wq->cur_work;
        ek_os_kernel_spin_unlock(flags);
        return empty ? 0 : -EAGAIN;
    }

    ek_os_kernel_spin_unlock(flags);

    union
    {
        void *align; // 抬高 union 的对齐到 EK_OS_SEM_STATIC_ALIGN
        uint8_t storage[EK_OS_SEM_STATIC_BUF_SIZE];
    } sem_buf;

    ek_os_sem_t *sem = ek_os_sem_create_static(0, sem_buf.storage, sizeof(sem_buf.storage));
    if (ek_is_err(sem)) return ek_ptr_err(sem);

    struct fence_work f = { .sem = sem };
    ek_os_work_init(&f.w, _fence_work);

    err = ek_os_workq_submit(wq, &f.w);
    if (err < 0)
    {
        ek_os_sem_destroy(sem);
        return err;
    }

    err = ek_os_sem_take(sem, timeout);

    // 超时或被打断时必须同步撤销栈上哨兵，避免回调在退栈后访问悬空指针
    if (err < 0) ek_os_workq_cancel_sync(&f.w, EK_OS_FOREVER);
    ek_os_sem_destroy(sem);

    return err;
}

#    if EKCFG_OS_ISR_WORKQ == 1
static union
{
    void *ptr_align;
    uint64_t align;
    uint8_t storage[EK_OS_WORKQ_STATIC_BUF_SIZE(EKCFG_OS_ISR_WORKQ_STACK)];
} s_isr_wq_buf;

static ek_os_workq_t *s_isr_wq;

int kernel_isr_workq_init(void)
{
    if (s_isr_wq) return 0;

    ek_os_workq_t *wq = ek_os_workq_create_static(
        s_isr_wq_buf.storage, sizeof(s_isr_wq_buf.storage), "isr workq", EKCFG_OS_ISR_WORKQ_PRIO);
    if (ek_is_err(wq)) return ek_ptr_err(wq);
    s_isr_wq = wq;
    return 0;
}

ek_os_workq_t *ek_os_workq_isr(void)
{
    return s_isr_wq;
}
#    endif

#endif /* EKCFG_OS == 1 */
