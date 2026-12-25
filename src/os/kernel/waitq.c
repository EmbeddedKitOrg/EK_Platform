/**
 * @file waitq.c
 * @brief RTOS 优先级有序等待队列原语实现
 * @author N1netyNine99
 */

#include "ek/os/kernel.h"

#if EKCFG_OS == 1

#    include "os_priv.h"

static void _waitq_timeout_cb(os_timeout_t *t, uint64_t now)
{
    __EK_UNUSED(now);

    os_thread_t *thrd = EK_CONTAINER_OF(t, os_thread_t, sched_link.timeout);
    ek_list_remove(&thrd->wait.node);
    os_sched_unblock_locked(thrd, -ETIMEDOUT);
    os_sched_reschedule_locked();
}

void os_waitq_wake_thread_locked(os_thread_t *thrd, int err)
{
    ek_list_remove(&thrd->wait.node);
    os_sched_unblock_locked(thrd, err);
}

void os_waitq_enqueue_locked(ek_list_node_t *wait_list, os_thread_t *thrd)
{
    ek_list_node_t *pnode = NULL;
    ek_list_foreach(pnode, wait_list)
    {
        const os_thread_t *pthrd = EK_CONTAINER_OF(pnode, os_thread_t, wait.node);
        if (thrd->sched.prio < pthrd->sched.prio) break;
    }
    ek_list_insert_before(pnode, &thrd->wait.node);
}

void os_waitq_requeue_locked(ek_list_node_t *wait_list, os_thread_t *thrd)
{
    ek_list_remove(&thrd->wait.node);
    os_waitq_enqueue_locked(wait_list, thrd);
}

int os_waitq_wait_locked(ek_list_node_t *wait_list, int64_t timeout, uint32_t irq_flags)
{
    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(irq_flags);
        return -EPERM;
    }

    cur->wait_err = 0;
    os_waitq_enqueue_locked(wait_list, cur);

    os_timeout_defer_begin_locked();
    os_sched_block_locked(cur, timeout, _waitq_timeout_cb);
    os_sched_reschedule_locked();
    os_timeout_defer_end_locked();

    ek_os_kernel_spin_unlock(irq_flags);
    ek_arch_isb();

    return cur->wait_err;
}

bool os_waitq_wake_one_locked(ek_list_node_t *wait_list, int err)
{
    if (ek_list_is_empty(wait_list)) return false;

    os_thread_t *thrd = EK_CONTAINER_OF(ek_list_get_first(wait_list), os_thread_t, wait.node);
    ek_list_remove(&thrd->wait.node);
    os_sched_unblock_locked(thrd, err);
    return true;
}

bool os_waitq_wake_all_locked(ek_list_node_t *wait_list, int err)
{
    bool woke = false;
    ek_list_node_t *pos = NULL;
    ek_list_node_t *n = NULL;

    os_timeout_defer_begin_locked();
    ek_list_foreach_safe(pos, n, wait_list)
    {
        os_thread_t *thrd = EK_CONTAINER_OF(pos, os_thread_t, wait.node);
        ek_list_remove(&thrd->wait.node);
        os_sched_unblock_locked(thrd, err);
        woke = true;
    }
    os_timeout_defer_end_locked();

    return woke;
}

#endif /* EKCFG_OS == 1 */
