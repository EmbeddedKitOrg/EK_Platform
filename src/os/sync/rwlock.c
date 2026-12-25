/**
 * @file rwlock.c
 * @brief RTOS 读写锁实现（支持多读者共享、单写者独占与写者优先唤醒）
 * @author N1netyNine99
 */

#include "ek/os/rwlock.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"

struct ek_os_rwlock
{
    os_thread_t *w_owner; /**< 当前写锁持有者线程指针；NULL 表示无人持写锁 */
    ek_list_node_t w_wait; /**< 等待写锁的线程链表，按线程有效优先级升序 */
    ek_list_node_t r_wait; /**< 等待读锁的线程链表，按线程有效优先级升序 */
    uint32_t r_counters; /**< 当前活跃读锁计数（含刚被唤醒并预分配读权的读者） */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                       ((uintptr_t)0x52574C4BUL)
#    define RWLOCK_HDR                  (sizeof(void *))
#    define RWLOCK_FROM_BUF(buf)        ((ek_os_rwlock_t *)(uintptr_t)((uintptr_t)(buf) + RWLOCK_HDR))
#    define RWLOCK_TO_BUF(rwlock)       ((void *)(uintptr_t)((uintptr_t)(rwlock) - RWLOCK_HDR))
#    define RWLOCK_GET_MAGIC(rwlock)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(rwlock) - RWLOCK_HDR))
#    define RWLOCK_SET_MAGIC(rwlock, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(rwlock) - RWLOCK_HDR) = (uintptr_t)(v))

static_assert(RWLOCK_HDR + sizeof(ek_os_rwlock_t) <= EK_OS_RWLOCK_STATIC_BUF_SIZE,
              "EK_OS_RWLOCK_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_rwlock_t) <= EK_OS_RWLOCK_STATIC_ALIGN,
              "ek_os_rwlock_t alignment exceeds EK_OS_RWLOCK_STATIC_ALIGN");

static inline void _setup(ek_os_rwlock_t *rwlock)
{
    rwlock->w_owner = NULL;
    rwlock->r_counters = 0;
    ek_list_init(&rwlock->r_wait);
    ek_list_init(&rwlock->w_wait);
}

ek_os_rwlock_t *ek_os_rwlock_create(void)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);

    ek_os_rwlock_t *rwlock = ek_malloc(sizeof(*rwlock));
    if (!rwlock) return ek_err_ptr(-ENOMEM);

    rwlock->mem_owned = true;
    _setup(rwlock);
    return rwlock;
}

ek_os_rwlock_t *ek_os_rwlock_create_static(void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_RWLOCK_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_RWLOCK_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_rwlock_t *rwlock = RWLOCK_FROM_BUF(buf);
    RWLOCK_SET_MAGIC(rwlock, MAGIC);

    rwlock->mem_owned = false;
    _setup(rwlock);

    return rwlock;
}

static inline bool _rwlock_valid(const ek_os_rwlock_t *rwlock)
{
    if (ek_is_err_or_null(rwlock)) return false;
    if (rwlock->mem_owned) return true;
    return RWLOCK_GET_MAGIC(rwlock) == MAGIC;
}

void ek_os_rwlock_destroy(ek_os_rwlock_t *rwlock)
{
    if (ek_arch_in_isr()) return;
    if (!_rwlock_valid(rwlock)) return;

    uint32_t flags = ek_os_kernel_spin_lock();

    bool owned = rwlock->mem_owned;
    rwlock->w_owner = NULL;
    rwlock->r_counters = 0U;
    bool woke = os_waitq_wake_all_locked(&rwlock->r_wait, -ECANCELED);
    woke |= os_waitq_wake_all_locked(&rwlock->w_wait, -ECANCELED);

    if (!owned) RWLOCK_SET_MAGIC(rwlock, 0U);
    if (woke) os_sched_reschedule_locked();

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(rwlock);
}

int ek_os_rwlock_wlock(ek_os_rwlock_t *rwlock, int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_rwlock_valid(rwlock)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (rwlock->w_owner == cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EDEADLK;
    }

    if (!rwlock->r_counters && !rwlock->w_owner)
    {
        rwlock->w_owner = cur;
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    return os_waitq_wait_locked(&rwlock->w_wait, timeout, flags);
}

int ek_os_rwlock_rlock(ek_os_rwlock_t *rwlock, int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_rwlock_valid(rwlock)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (rwlock->w_owner == cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EDEADLK;
    }

    if (rwlock->w_owner || !ek_list_is_empty(&rwlock->w_wait))
    {
        if (!timeout)
        {
            ek_os_kernel_spin_unlock(flags);
            return -EAGAIN;
        }

        return os_waitq_wait_locked(&rwlock->r_wait, timeout, flags);
    }

    if (rwlock->r_counters == UINT32_MAX)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EOVERFLOW;
    }

    rwlock->r_counters++;
    ek_os_kernel_spin_unlock(flags);
    return 0;
}

static inline bool _rwlock_wakeup_locked(ek_os_rwlock_t *rwlock)
{
    if (!ek_list_is_empty(&rwlock->w_wait))
    {
        ek_list_node_t *header = ek_list_get_first(&rwlock->w_wait);
        os_thread_t *thrd = EK_CONTAINER_OF(header, os_thread_t, wait.node);
        os_waitq_wake_thread_locked(thrd, 0);
        rwlock->w_owner = thrd;
        return true;
    }

    bool woke = false;
    os_timeout_defer_begin_locked();
    while (os_waitq_wake_one_locked(&rwlock->r_wait, 0))
    {
        rwlock->r_counters++;
        woke = true;
    }
    os_timeout_defer_end_locked();
    return woke;
}

int ek_os_rwlock_wunlock(ek_os_rwlock_t *rwlock)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_rwlock_valid(rwlock)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (rwlock->w_owner != cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    rwlock->w_owner = NULL;

    bool woke = _rwlock_wakeup_locked(rwlock);

    if (woke) os_sched_reschedule_locked();
    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_rwlock_runlock(ek_os_rwlock_t *rwlock)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_rwlock_valid(rwlock)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (!rwlock->r_counters)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (--rwlock->r_counters == 0U)
    {
        bool woke = _rwlock_wakeup_locked(rwlock);
        if (woke) os_sched_reschedule_locked();
    }

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

#endif /* EKCFG_OS == 1 */
