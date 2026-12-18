/**
 * @file thread.c
 * @brief RTOS 线程创建、挂起、恢复、优先级调整与终止实现
 * @author N1netyNine99
 */

#include "ek/os/thread.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"
#    include "ek/core/assert.h"

#    if EKCFG_STATIC_ALLOC == 1
static_assert(EK_OS_THREAD_TCB_SIZE >= sizeof(os_thread_t), "EK_OS_THREAD_TCB_SIZE is smaller than os_thread_t");
#    endif

void thread_entry_wrapper(ek_os_thread_fn_t entry, void *arg)
{
    void *ret = entry(arg);
    ek_os_thread_exit(ret);
}

static int _thread_setup(os_thread_t *thrd,
                         const char *name,
                         ek_os_thread_fn_t fn,
                         void *arg,
                         uint8_t prio,
                         void *stack_base,
                         size_t stack_size,
                         void *stack_top,
                         bool stack_owned)
{
    memset(thrd, 0, sizeof(*thrd));

    size_t name_len = strlen(name);
    if (name_len >= EKCFG_OS_THREAD_NAME_LEN)
    {
        name_len = EKCFG_OS_THREAD_NAME_LEN - 1;
    }

    memcpy(thrd->name, name, name_len);
    thrd->name[name_len] = '\0';
    thrd->stack.base = stack_base;
    thrd->stack.size = stack_size;
    thrd->stack.owned = stack_owned;
    thrd->fn = fn;
    thrd->arg = arg;
    // 数值越低 优先级越高
    thrd->sched.base_prio = EK_MIN(prio, (uint8_t)EKCFG_OS_THREAD_MIN_PRIO);

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    thrd->sched.time_slice = TIMESLICE_TICKS;
#    endif

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    memset(stack_base, EK_OS_STACK_MAGIC_BYTE, stack_size);
    thrd->debug.high_water_mark = 0U;
#    endif

    thrd->arch.sp = (uintptr_t)ek_arch_stack_init(stack_top, fn, arg, kernel_thread_exit);
    thrd->sched.state = EK_OS_THREAD_READY;
    thrd->sched.sched_lock = 0;
    thrd->wait.deadline = 0;
    thrd->sched.prio = thrd->sched.base_prio;
    thrd->lock.waiting_lock = NULL;

    ek_list_init(&thrd->sched.state_node);
    ek_list_init(&thrd->wait.node);
    ek_list_init(&thrd->join_wait);
    ek_list_init(&thrd->lock.owned_list);

    uint32_t flags = ek_os_kernel_spin_lock();
    int tid = kernel_alloc_thread_locked(thrd);
    if (tid <= 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return tid;
    }
    kernel_thread_ready_locked(thrd);
    kernel_schedule_locked();
    ek_os_kernel_spin_unlock(flags);

    return tid;
}

int ek_os_thread_create(const char *name, ek_os_thread_fn_t fn, void *arg, uint8_t prio, size_t size)
{
    if (ek_arch_in_isr()) return -EPERM;

    if (!name || !fn || size < EKCFG_OS_THREAD_MIN_STACK) return -EINVAL;

    size_t tcb_align = alignof(os_thread_t);
    size_t overhead = sizeof(os_thread_t) + tcb_align - 1U + 7U;
    if (size > SIZE_MAX - overhead) return -EINVAL;

    size_t stack_size = EK_ALIGN_UP(size, 8);
    uint8_t *buf = ek_malloc(sizeof(os_thread_t) + stack_size + tcb_align - 1U);
    if (!buf) return -ENOMEM;

    uintptr_t tcb_addr = EK_ALIGN_UP((uintptr_t)buf + stack_size, tcb_align);
    uintptr_t stack_top = EK_ALIGN_DOWN(tcb_addr, 8);
    os_thread_t *thrd = (os_thread_t *)tcb_addr;
    int tid =
        _thread_setup(thrd, name, fn, arg, prio, buf, (size_t)(stack_top - (uintptr_t)buf), (void *)stack_top, true);
    if (tid <= 0)
    {
        ek_free(buf);
    }

    return tid;
}

int ek_os_thread_create_static(
    const char *name, ek_os_thread_fn_t fn, void *arg, uint8_t prio, void *stack, size_t size)
{
    if (ek_arch_in_isr()) return -EPERM;

    if (!name || !fn || !stack || size < sizeof(os_thread_t) + EKCFG_OS_THREAD_MIN_STACK)
    {
        return -EINVAL;
    }

    uintptr_t stack_ptr = (uintptr_t)stack;
    if (size > UINTPTR_MAX - stack_ptr)
    {
        return -EINVAL;
    }

    uintptr_t mem_end = stack_ptr + size;
    uintptr_t tcb_addr = EK_ALIGN_DOWN(mem_end - sizeof(os_thread_t), alignof(os_thread_t));
    uintptr_t stack_top = EK_ALIGN_DOWN(tcb_addr, 8);
    uintptr_t stack_base = EK_ALIGN_UP(stack, 8);

    if (stack_top <= stack_base || (stack_top - stack_base) < EKCFG_OS_THREAD_MIN_STACK)
    {
        return -EINVAL;
    }

    os_thread_t *thrd = (os_thread_t *)tcb_addr;
    return _thread_setup(
        thrd, name, fn, arg, prio, (void *)stack_base, (size_t)(stack_top - stack_base), (void *)stack_top, false);
}

static int _thread_get_locked(int tid, bool allow_idle, os_thread_t **out_thrd)
{
    os_thread_t *thrd = kernel_tid_to_thread_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        return -ESRCH;
    }
    if (!allow_idle && kernel_is_idle_thread(thrd))
    {
        return -EPERM;
    }
    *out_thrd = thrd;
    return 0;
}

int ek_os_thread_suspend(int tid)
{
    if (ek_arch_in_isr()) return -EPERM;

    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();
    int err = _thread_get_locked(tid, false, &thrd);
    if (err == 0)
    {
        ek_assert(ek_list_is_empty(&thrd->lock.owned_list));

        kernel_thread_suspend_locked(thrd);
        if (thrd == g_cur_thrd || thrd == g_next_thrd)
        {
            kernel_schedule_locked();
        }
    }
    ek_os_kernel_spin_unlock(flags);
    return err;
}

int ek_os_thread_resume(int tid)
{
    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();
    int err = _thread_get_locked(tid, true, &thrd);
    if (err == 0 && thrd->sched.state == EK_OS_THREAD_SUSPEND)
    {
        kernel_thread_resume_locked(thrd);
        kernel_schedule_locked();
    }
    ek_os_kernel_spin_unlock(flags);
    return err;
}

int ek_os_thread_set_prio(int tid, uint8_t prio)
{
    if (ek_arch_in_isr()) return -EPERM;

    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();
    int err = _thread_get_locked(tid, false, &thrd);
    if (err == 0)
    {
        thrd->sched.base_prio = EK_MIN(prio, (uint8_t)EKCFG_OS_THREAD_MIN_PRIO);
        kernel_thread_recalc_prio_locked(thrd);
        kernel_schedule_locked();
    }
    ek_os_kernel_spin_unlock(flags);
    return err;
}

int ek_os_thread_get_prio(int tid, uint8_t *prio)
{
    if (!prio) return -EINVAL;

    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();
    int err = _thread_get_locked(tid, true, &thrd);
    if (!err) *prio = thrd->sched.prio;
    ek_os_kernel_spin_unlock(flags);
    return err;
}

static inline void _reap_locked(os_thread_t *thrd, uint32_t flags, void **retval)
{
    void *ret = thrd->retval;
    bool owned = thrd->stack.owned;
    void *buf = thrd->stack.base;

    kernel_free_thread_locked(thrd->tid);
    thrd->sched.state = EK_OS_THREAD_UNUSED;
    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(buf);
    if (retval) *retval = ret;
}

int ek_os_thread_join(int tid, int64_t timeout, void **retval)
{
    if (ek_arch_in_isr()) return -EPERM;

    os_thread_t *cur = g_cur_thrd;
    if (!cur) return -EPERM;
    if (tid == cur->tid) return -EDEADLK;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *thrd = kernel_tid_to_thread_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }
    if (kernel_is_idle_thread(thrd))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (thrd->sched.state == EK_OS_THREAD_DEAD)
    {
        _reap_locked(thrd, flags, retval);
        return 0;
    }

    if (timeout == 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    if (!ek_list_is_empty(&thrd->join_wait))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    int err = kernel_wait_on_locked(&thrd->join_wait, timeout, flags);
    if (err < 0) return err;

    flags = ek_os_kernel_spin_lock();
    thrd = kernel_tid_to_thread_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }
    _reap_locked(thrd, flags, retval);
    return 0;
}

__EK_NO_RETURN void ek_os_thread_exit(void *retval)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = g_cur_thrd;

    if (cur && !kernel_is_idle_thread(cur))
    {
        kernel_thread_dead_locked(cur, retval);
        kernel_schedule_locked();
    }
    ek_os_kernel_spin_unlock(flags);

    for (;;)
    {
    }
}

int ek_os_thread_yield(void)
{
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = g_cur_thrd;
    if (!cur || cur->sched.state != EK_OS_THREAD_RUNNING || kernel_is_idle_thread(cur) || cur->sched.sched_lock)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    kernel_thread_yield_locked();
    ek_os_kernel_spin_unlock(flags);
    ek_arch_isb();

    return 0;
}

int ek_os_thread_sleep(int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (timeout < 0) return -EINVAL;
    if (timeout == 0) return 0;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = g_cur_thrd;
    if (!cur || kernel_is_idle_thread(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    cur->wait.err = 0;
    kernel_thread_block_locked(cur, timeout);
    kernel_schedule_locked();
    ek_os_kernel_spin_unlock(flags);
    ek_arch_isb();

    int err = cur->wait.err;
    return (err == -ETIMEDOUT) ? 0 : err;
}

int ek_os_thread_state(int tid)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    const os_thread_t *thrd = kernel_tid_to_thread_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }

    const uint8_t state = thrd->sched.state;
    ek_os_kernel_spin_unlock(flags);
    return (int)state;
}

int ek_os_thread_interrupt(int tid)
{
    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _thread_get_locked(tid, false, &thrd);
    if (!err && thrd->sched.state == EK_OS_THREAD_BLOCK)
    {
        ek_os_mutex_t *wlock = (ek_os_mutex_t *)thrd->lock.waiting_lock;
        kernel_thread_unblock_locked(thrd, -EINTR);
        if (wlock && wlock->owner) kernel_thread_recalc_prio_locked((os_thread_t *)wlock->owner);
        kernel_schedule_locked();
    }

    ek_os_kernel_spin_unlock(flags);
    return err;
}

int ek_os_thread_abort(int tid)
{
    if (ek_arch_in_isr()) return -EPERM;

    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();

    int err = _thread_get_locked(tid, false, &thrd);
    if (err)
    {
        ek_os_kernel_spin_unlock(flags);
        return err;
    }

    bool is_self = (thrd == g_cur_thrd);
    if (!is_self && thrd->sched.sched_lock > 0U)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    kernel_thread_dead_locked(thrd, (void *)(intptr_t)-ECANCELED);
    kernel_schedule_locked();

    ek_os_kernel_spin_unlock(flags);

    if (is_self)
    {
        for (;;)
        {
        }
    }

    ek_arch_isb();
    return 0;
}

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2

int ek_os_thread_stack_high_water_mark(int tid, size_t *used, size_t *total)
{
    if (!used && !total) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *thrd = NULL;
    int err = _thread_get_locked(tid, true, &thrd);
    if (err == 0)
    {
        const uint8_t *p = (const uint8_t *)thrd->stack.base;
        size_t size = thrd->stack.size;
        size_t unused = 0U;

        while (unused < size && p[unused] == EK_OS_STACK_MAGIC_BYTE)
        {
            unused++;
        }

        size_t peak = size - unused;
        if (peak > thrd->debug.high_water_mark)
        {
            thrd->debug.high_water_mark = peak;
        }

        if (used) *used = thrd->debug.high_water_mark;
        if (total) *total = size;
    }
    ek_os_kernel_spin_unlock(flags);
    return err;
}

#    endif

#endif /* EKCFG_OS == 1 */
