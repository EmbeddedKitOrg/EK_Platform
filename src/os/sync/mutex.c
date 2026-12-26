/**
 * @file mutex.c
 * @brief RTOS 互斥量实现（支持可重入加锁、链式优先级继承与 Wait Morphing）
 * @author N1netyNine99
 */

#include "ek/os/mutex.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"

#    define MAGIC                     ((uintptr_t)0x4D555458UL)
#    define MUTEX_HDR                 (sizeof(void *))
#    define MUTEX_FROM_BUF(buf)       ((ek_os_mutex_t *)(uintptr_t)((uintptr_t)(buf) + MUTEX_HDR))
#    define MUTEX_TO_BUF(mutex)       ((void *)(uintptr_t)((uintptr_t)(mutex) - MUTEX_HDR))
#    define MUTEX_GET_MAGIC(mutex)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(mutex) - MUTEX_HDR))
#    define MUTEX_SET_MAGIC(mutex, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(mutex) - MUTEX_HDR) = (uintptr_t)(v))

static_assert(MUTEX_HDR + sizeof(ek_os_mutex_t) <= EK_OS_MUTEX_STATIC_BUF_SIZE,
              "EK_OS_MUTEX_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_mutex_t) <= EK_OS_MUTEX_STATIC_ALIGN,
              "ek_os_mutex_t alignment exceeds EK_OS_MUTEX_STATIC_ALIGN");

static inline bool _mutex_valid(const ek_os_mutex_t *mutex)
{
    if (ek_is_err_or_null(mutex)) return false;
    if (mutex->mem_owned) return true;
    return MUTEX_GET_MAGIC(mutex) == MAGIC;
}

static bool _mutex_wake_all_locked(ek_os_mutex_t *mutex, int err)
{
    bool woke = false;
    ek_list_node_t *pos = NULL;
    ek_list_node_t *n = NULL;

    os_timeout_defer_begin_locked();
    ek_list_foreach_safe(pos, n, &mutex->wait_list)
    {
        os_thread_t *thrd = EK_CONTAINER_OF(pos, os_thread_t, wait.node);
        thrd->lock.waiting_lock = NULL;
        os_waitq_wake_thread_locked(thrd, err);
        woke = true;
    }
    os_timeout_defer_end_locked();

    return woke;
}

static void _mutex_timeout_cb(os_timeout_t *t, uint64_t now)
{
    __EK_UNUSED(now);

    os_thread_t *thrd = EK_CONTAINER_OF(t, os_thread_t, sched_link.timeout);
    os_mutex_on_thread_cancel_wait_locked(thrd);
    os_sched_unblock_locked(thrd, -ETIMEDOUT);
    os_sched_reschedule_locked();
}

bool os_mutex_valid(const ek_os_mutex_t *mutex)
{
    return _mutex_valid(mutex);
}

void os_mutex_recalc_prio_locked(os_thread_t *thrd)
{
    for (int depth = 0; thrd && depth < EKCFG_OS_THREADS_MAX; depth++)
    {
        if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED) break;

        uint8_t target = thrd->sched.base_prio;
        ek_list_node_t *node = NULL;
        ek_list_foreach(node, &thrd->lock.owned_list)
        {
            ek_os_mutex_t *m = EK_CONTAINER_OF(node, ek_os_mutex_t, owner_node);
            if (!ek_list_is_empty(&m->wait_list))
            {
                const os_thread_t *top = EK_CONTAINER_OF(ek_list_get_first(&m->wait_list), os_thread_t, wait.node);
                if (top->sched.prio < target) target = top->sched.prio;
            }
        }

        if (target == thrd->sched.prio) break;

        os_sched_set_prio_locked(thrd, target);

        ek_os_mutex_t *wlock = (ek_os_mutex_t *)thrd->lock.waiting_lock;
        if (!wlock) break;

        os_waitq_requeue_locked(&wlock->wait_list, thrd);
        thrd = (os_thread_t *)wlock->owner;
    }
}

void os_mutex_on_thread_cancel_wait_locked(os_thread_t *thrd)
{
    if (!thrd) return;

    ek_os_mutex_t *wlock = (ek_os_mutex_t *)thrd->lock.waiting_lock;
    if (!wlock) return;

    thrd->lock.waiting_lock = NULL;
    ek_list_remove(&thrd->wait.node);
    if (wlock->owner) os_mutex_recalc_prio_locked((os_thread_t *)wlock->owner);
}

void os_mutex_on_thread_dead_locked(os_thread_t *thrd)
{
    if (!thrd) return;

    os_mutex_on_thread_cancel_wait_locked(thrd);

    ek_list_node_t *pos = NULL;
    ek_list_node_t *n = NULL;
    ek_list_foreach_safe(pos, n, &thrd->lock.owned_list)
    {
        ek_os_mutex_t *m = EK_CONTAINER_OF(pos, ek_os_mutex_t, owner_node);
        ek_list_remove(&m->owner_node);
        m->owner = NULL;
        m->lock_count = 0U;
        _mutex_wake_all_locked(m, -ECANCELED);
    }
}

void os_mutex_release_locked(ek_os_mutex_t *mutex)
{
    os_thread_t *cur = (os_thread_t *)mutex->owner;
    mutex->lock_count = 0U;
    ek_list_remove(&mutex->owner_node);

    if (!ek_list_is_empty(&mutex->wait_list))
    {
        os_thread_t *next = EK_CONTAINER_OF(ek_list_get_first(&mutex->wait_list), os_thread_t, wait.node);
        next->lock.waiting_lock = NULL;

        mutex->owner = next;
        mutex->lock_count = 1U;
        ek_list_insert_tail(&next->lock.owned_list, &mutex->owner_node);
        os_waitq_wake_thread_locked(next, 0);
    }
    else
    {
        mutex->owner = NULL;
    }

    os_mutex_recalc_prio_locked(cur);
}

void os_mutex_wait_morph_locked(os_thread_t *thrd, ek_os_mutex_t *mutex)
{
    // 已收到条件信号进入无限等锁阶段，先解除原条件等待的超时定时器
    os_timeout_abort_locked(&thrd->sched_link.timeout);

    thrd->wait.data = NULL;
    thrd->wait_err = 0;
    thrd->lock.waiting_lock = mutex;

    os_waitq_requeue_locked(&mutex->wait_list, thrd);
    if (mutex->owner)
    {
        os_mutex_recalc_prio_locked((os_thread_t *)mutex->owner);
    }
}

ek_os_mutex_t *ek_os_mutex_create(void)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);

    ek_os_mutex_t *mutex = ek_malloc(sizeof(*mutex));
    if (!mutex) return ek_err_ptr(-ENOMEM);

    mutex->lock_count = 0U;
    mutex->mem_owned = true;
    mutex->owner = NULL;
    ek_list_init(&mutex->wait_list);
    ek_list_init(&mutex->owner_node);

    return mutex;
}

ek_os_mutex_t *ek_os_mutex_create_static(void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_MUTEX_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_MUTEX_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_mutex_t *mutex = MUTEX_FROM_BUF(buf);
    MUTEX_SET_MAGIC(mutex, MAGIC);

    mutex->lock_count = 0U;
    mutex->mem_owned = false;
    mutex->owner = NULL;
    ek_list_init(&mutex->wait_list);
    ek_list_init(&mutex->owner_node);

    return mutex;
}

void ek_os_mutex_destroy(ek_os_mutex_t *mutex)
{
    if (ek_arch_in_isr()) return;
    if (!_mutex_valid(mutex)) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = mutex->mem_owned;
    os_thread_t *owner = (os_thread_t *)mutex->owner;

    if (owner)
    {
        ek_list_remove(&mutex->owner_node);
        mutex->owner = NULL;
        mutex->lock_count = 0U;
    }

    bool woke = _mutex_wake_all_locked(mutex, -ECANCELED);
    if (owner) os_mutex_recalc_prio_locked(owner);
    if (woke || owner) os_sched_reschedule_locked();
    if (!owned) MUTEX_SET_MAGIC(mutex, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(mutex);
}

int ek_os_mutex_lock(ek_os_mutex_t *mutex, int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_mutex_valid(mutex)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    os_thread_t *owner = (os_thread_t *)mutex->owner;
    if (!owner)
    {
        mutex->owner = cur;
        mutex->lock_count = 1U;
        ek_list_insert_tail(&cur->lock.owned_list, &mutex->owner_node);
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (owner == cur)
    {
        int err = 0;
        if (mutex->lock_count < UINT32_MAX) mutex->lock_count++;
        else err = -EOVERFLOW;
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    cur->wait_err = 0;
    cur->lock.waiting_lock = mutex;

    os_timeout_defer_begin_locked();
    os_waitq_enqueue_locked(&mutex->wait_list, cur);
    os_mutex_recalc_prio_locked(owner);
    os_sched_block_locked(cur, timeout, _mutex_timeout_cb);
    os_sched_reschedule_locked();
    os_timeout_defer_end_locked();

    ek_os_kernel_spin_unlock(flags);
    ek_arch_isb();

    flags = ek_os_kernel_spin_lock();
    cur->lock.waiting_lock = NULL;
    int err = cur->wait_err;
    ek_os_kernel_spin_unlock(flags);

    return err;
}

int ek_os_mutex_unlock(ek_os_mutex_t *mutex)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_mutex_valid(mutex)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || (os_thread_t *)mutex->owner != cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (--mutex->lock_count)
    {
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    os_mutex_release_locked(mutex);
    os_sched_reschedule_locked();
    ek_os_kernel_spin_unlock(flags);

    return 0;
}

#endif /* EKCFG_OS == 1 */
