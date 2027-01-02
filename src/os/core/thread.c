/**
 * @file thread.c
 * @brief RTOS 线程生命周期管理、TID 槽位表与调度交互实现
 * @author N1netyNine99
 */

#include "ek/os/thread.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"
#    include "ek/core/assert.h"

#    define TID_SLOT_BITS       6
#    define TID_SLOT_MASK       ((1U << TID_SLOT_BITS) - 1U)
#    define MAKE_TID(gen, slot) ((int)(((uint32_t)(gen) << TID_SLOT_BITS) | (uint32_t)(slot)))
#    define TID_SLOT(tid)       ((uint32_t)(tid) & TID_SLOT_MASK)

static_assert(EKCFG_OS_THREADS_MAX <= (1U << TID_SLOT_BITS), "EKCFG_OS_THREADS_MAX exceeds TID_SLOT_BITS capacity");
static_assert(_EK_OS_TCB_CTRL_SIZE >= sizeof(os_thread_t), "_EK_OS_TCB_CTRL_SIZE is smaller than os_thread_t");
static_assert(EK_OS_THREAD_TCB_SIZE >= sizeof(os_thread_t), "EK_OS_THREAD_TCB_SIZE is smaller than os_thread_t");

typedef struct
{
    os_thread_t *thrd; /**< 槽位绑定的线程控制块指针；NULL 表示空闲 */
    uint16_t gen; /**< 槽位代数计数（非 0），防止槽位复用后旧 TID 误匹配 */
} thread_slot_t;

static thread_slot_t s_all_threads[EKCFG_OS_THREADS_MAX];
static os_thread_t *s_idle_thrd;
static ek_list_node_t s_reap_list = EK_LIST_HEAD_INIT(s_reap_list);

__EK_WEAK void os_thread_on_exit_hook(void)
{
}

void thread_entry_wrapper(ek_os_thread_fn_t entry, void *arg)
{
    void *ret = entry(arg);
    ek_os_thread_exit(ret);
}

void os_thread_exit_trampoline(void)
{
    ek_os_thread_exit(NULL);
}

int os_thread_alloc_locked(os_thread_t *thrd)
{
    if (!thrd) return -EINVAL;

    for (int i = 0; i < EKCFG_OS_THREADS_MAX; i++)
    {
        if (!s_all_threads[i].thrd)
        {
            s_all_threads[i].thrd = thrd;
            if (++s_all_threads[i].gen == 0U) s_all_threads[i].gen = 1U;
            int tid = MAKE_TID(s_all_threads[i].gen, i);
            thrd->tid = tid;
            return tid;
        }
    }
    return -ENOSPC;
}

void os_thread_free_locked(int tid)
{
    if (tid <= 0) return;

    uint32_t slot = TID_SLOT(tid);
    if (slot >= EKCFG_OS_THREADS_MAX) return;

    os_thread_t *thrd = s_all_threads[slot].thrd;
    if (thrd && thrd->tid == tid)
    {
        s_all_threads[slot].thrd = NULL;
    }
}

os_thread_t *os_thread_lookup_locked(int tid)
{
    if (tid <= 0) return NULL;

    uint32_t slot = TID_SLOT(tid);
    if (slot >= EKCFG_OS_THREADS_MAX) return NULL;

    os_thread_t *thrd = s_all_threads[slot].thrd;
    if (!thrd || thrd->tid != tid) return NULL;

    return thrd;
}

void os_thread_set_idle(os_thread_t *idle)
{
    s_idle_thrd = idle;
}

bool os_thread_is_idle(const os_thread_t *thrd)
{
    return thrd && (thrd == s_idle_thrd);
}

static void _sleep_timeout_cb(os_timeout_t *t, uint64_t now)
{
    __EK_UNUSED(now);

    os_thread_t *thrd = EK_CONTAINER_OF(t, os_thread_t, sched_link.timeout);
    os_sched_unblock_locked(thrd, -ETIMEDOUT);
    os_sched_reschedule_locked();
}

static int _thread_setup(os_thread_t *thrd,
                         const char *name,
                         ek_os_thread_fn_t fn,
                         void *arg,
                         uint8_t prio,
                         void *stack_base,
                         size_t stack_size,
                         void *stack_top,
                         void *tls_block,
                         bool stack_owned)
{
    memset(thrd, 0, sizeof(*thrd));

    size_t name_len = strlen(name);
    if (name_len >= EKCFG_OS_THREAD_NAME_LEN)
    {
        name_len = EKCFG_OS_THREAD_NAME_LEN - 1U;
    }

    memcpy(thrd->name, name, name_len);
    thrd->name[name_len] = '\0';
    thrd->stack.base = stack_base;
    thrd->stack.size = stack_size;
    thrd->sched.stack_owned = stack_owned ? 1U : 0U;
    thrd->fn = fn;
    thrd->arg = arg;
    // 数值越低优先级越高
    thrd->sched.base_prio = EK_MIN(prio, (uint8_t)EKCFG_OS_THREAD_MIN_PRIO);
    thrd->sched.prio = thrd->sched.base_prio;
    thrd->sched.state = EK_OS_THREAD_READY;
    thrd->sched.sched_lock = 0U;

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    thrd->sched.time_slice = TIMESLICE_TICKS;
#    endif

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    memset(stack_base, EK_OS_STACK_MAGIC_BYTE, stack_size);
    thrd->debug.high_water_mark = 0U;
#    endif

#    if EKCFG_OS_TLS == 1
    thrd->arch.tls = tls_block;
    thrd->emutls = NULL;
    if (tls_block) os_tls_init_block(tls_block);
#    else
    __EK_UNUSED(tls_block);
#    endif

    thrd->arch.sp = (uintptr_t)ek_arch_stack_init(stack_top, fn, arg, os_thread_exit_trampoline);
    thrd->lock.waiting_lock = NULL;

    os_timeout_node_init(&thrd->sched_link.timeout);
    ek_list_init(&thrd->wait.node);
    ek_list_init(&thrd->join_wait);
    ek_list_init(&thrd->lock.owned_list);

    uint32_t flags = ek_os_kernel_spin_lock();
    int tid = os_thread_alloc_locked(thrd);
    if (tid <= 0)
    {
        ek_os_kernel_spin_unlock(flags);
        return tid;
    }
    os_sched_ready_locked(thrd);
    os_sched_reschedule_locked();
    ek_os_kernel_spin_unlock(flags);

    return tid;
}

int ek_os_thread_create(const char *name, ek_os_thread_fn_t fn, void *arg, uint8_t prio, size_t size)
{
    if (ek_arch_in_isr()) return -EPERM;

    if (!name || !fn || size < EKCFG_OS_THREAD_MIN_STACK) return -EINVAL;

    os_thread_reap_detached();

    size_t tcb_align = alignof(os_thread_t);
    size_t tls_extra = 0U;
#    if EKCFG_OS_TLS == 1
    size_t tls_size = os_tls_block_size();
    size_t tls_align = os_tls_block_align();
    if (tls_size)
    {
        if (tls_size > (SIZE_MAX - (tls_align - 1U))) return -EINVAL;
        tls_extra = tls_size + tls_align - 1U;
    }
#    endif

    size_t base_overhead = sizeof(os_thread_t) + tcb_align - 1U + 7U;
    if ((tls_extra > (SIZE_MAX - base_overhead)) || (size > (SIZE_MAX - base_overhead - tls_extra)))
    {
        return -EINVAL;
    }

    size_t stack_size = EK_ALIGN_UP(size, 8);
    size_t alloc_size = stack_size + 7U + tls_extra + sizeof(os_thread_t) + tcb_align - 1U;
    uint8_t *buf = ek_malloc(alloc_size);
    if (!buf) return -ENOMEM;

    uintptr_t mem_end = (uintptr_t)buf + alloc_size;
    uintptr_t tcb_addr = EK_ALIGN_DOWN(mem_end - sizeof(os_thread_t), tcb_align);
    uintptr_t tls_addr = tcb_addr;
    void *tls_block = NULL;
#    if EKCFG_OS_TLS == 1
    if (tls_size)
    {
        tls_addr = EK_ALIGN_DOWN(tcb_addr - tls_size, tls_align);
        tls_block = (void *)tls_addr;
    }
#    endif
    uintptr_t stack_top = EK_ALIGN_DOWN(tls_addr, 8);
    os_thread_t *thrd = (os_thread_t *)tcb_addr;
    int tid = _thread_setup(
        thrd, name, fn, arg, prio, buf, (size_t)(stack_top - (uintptr_t)buf), (void *)stack_top, tls_block, true);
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

    os_thread_reap_detached();

    uintptr_t stack_ptr = (uintptr_t)stack;
    if (size > UINTPTR_MAX - stack_ptr)
    {
        return -EINVAL;
    }

    uintptr_t mem_end = stack_ptr + size;
    uintptr_t tcb_addr = EK_ALIGN_DOWN(mem_end - sizeof(os_thread_t), alignof(os_thread_t));
    uintptr_t tls_addr = tcb_addr;
    void *tls_block = NULL;
#    if EKCFG_OS_TLS == 1
    size_t tls_size = os_tls_block_size();
    if (tls_size)
    {
        size_t tls_align = os_tls_block_align();
        if ((tcb_addr - stack_ptr) < tls_size) return -EINVAL;
        tls_addr = EK_ALIGN_DOWN(tcb_addr - tls_size, tls_align);
        if (tls_addr < stack_ptr) return -EINVAL;
        tls_block = (void *)tls_addr;
    }
#    endif
    uintptr_t stack_top = EK_ALIGN_DOWN(tls_addr, 8);
    uintptr_t stack_base = EK_ALIGN_UP(stack, 8);

    if (stack_top <= stack_base || (stack_top - stack_base) < EKCFG_OS_THREAD_MIN_STACK)
    {
        return -EINVAL;
    }

    os_thread_t *thrd = (os_thread_t *)tcb_addr;
    return _thread_setup(thrd,
                         name,
                         fn,
                         arg,
                         prio,
                         (void *)stack_base,
                         (size_t)(stack_top - stack_base),
                         (void *)stack_top,
                         tls_block,
                         false);
}

static int _thread_get_locked(int tid, bool allow_idle, os_thread_t **out_thrd)
{
    os_thread_t *thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        return -ESRCH;
    }
    if (!allow_idle && os_thread_is_idle(thrd))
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
    if (!err)
    {
        ek_assert(ek_list_is_empty(&thrd->lock.owned_list));

        os_timeout_defer_begin_locked();
        os_mutex_on_thread_cancel_wait_locked(thrd);
        ek_list_remove(&thrd->wait.node);
        os_sched_suspend_locked(thrd);
        if (thrd == os_sched_current_thread() || thrd == g_next_thrd)
        {
            os_sched_reschedule_locked();
        }
        os_timeout_defer_end_locked();
    }
    ek_os_kernel_spin_unlock(flags);
    return err;
}

int ek_os_thread_resume(int tid)
{
    os_thread_t *thrd = NULL;
    uint32_t flags = ek_os_kernel_spin_lock();
    int err = _thread_get_locked(tid, true, &thrd);
    if (!err && thrd->sched.state == EK_OS_THREAD_SUSPEND)
    {
        os_sched_resume_locked(thrd);
        os_sched_reschedule_locked();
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
    if (!err)
    {
        thrd->sched.base_prio = EK_MIN(prio, (uint8_t)EKCFG_OS_THREAD_MIN_PRIO);
        os_mutex_recalc_prio_locked(thrd);
        os_sched_reschedule_locked();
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
    bool owned = thrd->sched.stack_owned != 0U;
    void *buf = thrd->stack.base;
#    if EKCFG_OS_TLS == 1
    void *emutls = thrd->emutls;
    thrd->emutls = NULL;
    thrd->arch.tls = NULL;
#    endif

    ek_list_remove(&thrd->wait.node);
    os_thread_free_locked(thrd->tid);
    thrd->sched.state = EK_OS_THREAD_UNUSED;
    ek_os_kernel_spin_unlock(flags);

#    if EKCFG_OS_TLS == 1
    os_tls_cleanup(emutls);
#    endif
    if (owned) ek_free(buf);
    if (retval) *retval = ret;
}

void os_thread_reap_detached(void)
{
    if (ek_arch_in_isr()) return;

    for (;;)
    {
        uint32_t flags = ek_os_kernel_spin_lock();
        os_thread_t *cur = os_sched_current_thread();
        os_thread_t *victim = NULL;

        ek_list_node_t *pos = NULL;
        ek_list_foreach(pos, &s_reap_list)
        {
            os_thread_t *thrd = EK_CONTAINER_OF(pos, os_thread_t, wait.node);
            if (thrd != cur)
            {
                victim = thrd;
                break;
            }
        }

        if (!victim)
        {
            ek_os_kernel_spin_unlock(flags);
            return;
        }

        _reap_locked(victim, flags, NULL);
    }
}

int ek_os_thread_detach(int tid)
{
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }
    if (os_thread_is_idle(thrd))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }
    if (thrd->sched.detached || !ek_list_is_empty(&thrd->join_wait))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EINVAL;
    }

    thrd->sched.detached = 1U;
    if (thrd->sched.state == EK_OS_THREAD_DEAD)
    {
        if (thrd != os_sched_current_thread())
        {
            _reap_locked(thrd, flags, NULL);
            return 0;
        }
        ek_list_insert_tail(&s_reap_list, &thrd->wait.node);
    }

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_thread_set_name(int tid, const char *name)
{
    if (!name) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }

    size_t len = strlen(name);
    if (len >= EKCFG_OS_THREAD_NAME_LEN)
    {
        len = EKCFG_OS_THREAD_NAME_LEN - 1U;
    }
    memcpy(thrd->name, name, len);
    thrd->name[len] = '\0';

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_thread_get_name(int tid, char *buf, size_t size)
{
    if (!buf || !size) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();
    const os_thread_t *thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }

    size_t len = strlen(thrd->name);
    if (len + 1U > size)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ERANGE;
    }
    memcpy(buf, thrd->name, len + 1U);

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_thread_join(int tid, int64_t timeout, void **retval)
{
    if (ek_arch_in_isr()) return -EPERM;

    os_thread_t *cur = os_sched_current_thread();
    if (!cur) return -EPERM;
    if (tid == cur->tid) return -EDEADLK;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }
    if (os_thread_is_idle(thrd))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }
    if (thrd->sched.detached)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EINVAL;
    }

    if (thrd->sched.state == EK_OS_THREAD_DEAD)
    {
        _reap_locked(thrd, flags, retval);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    if (!ek_list_is_empty(&thrd->join_wait))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    int err = os_waitq_wait_locked(&thrd->join_wait, timeout, flags);
    if (err < 0) return err;

    flags = ek_os_kernel_spin_lock();
    thrd = os_thread_lookup_locked(tid);
    if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }
    _reap_locked(thrd, flags, retval);
    return 0;
}

static void _thread_terminate_locked(os_thread_t *thrd, void *retval)
{
    if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED) return;

    os_timeout_defer_begin_locked();
    os_mutex_on_thread_dead_locked(thrd);
    ek_list_remove(&thrd->wait.node);
    os_sched_dead_locked(thrd, retval);
    os_waitq_wake_all_locked(&thrd->join_wait, 0);
    if (thrd->sched.detached)
    {
        ek_list_insert_tail(&s_reap_list, &thrd->wait.node);
    }
    os_sched_reschedule_locked();
    os_timeout_defer_end_locked();
}

__EK_NO_RETURN void ek_os_thread_exit(void *retval)
{
    if (!ek_arch_in_isr())
    {
        os_thread_on_exit_hook();
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = os_sched_current_thread();

    if (cur && !os_thread_is_idle(cur))
    {
        _thread_terminate_locked(cur, retval);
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
    os_thread_t *cur = os_sched_current_thread();
    if (!cur || cur->sched.state != EK_OS_THREAD_RUNNING || os_thread_is_idle(cur) || cur->sched.sched_lock)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    os_sched_yield_locked();
    ek_os_kernel_spin_unlock(flags);
    ek_arch_isb();

    return 0;
}

int ek_os_thread_sleep(int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (timeout < 0) return -EINVAL;
    if (!timeout) return 0;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    cur->wait_err = 0;
    os_timeout_defer_begin_locked();
    os_sched_block_locked(cur, timeout, _sleep_timeout_cb);
    os_sched_reschedule_locked();
    os_timeout_defer_end_locked();

    ek_os_kernel_spin_unlock(flags);
    ek_arch_isb();

    int err = cur->wait_err;
    return (err == -ETIMEDOUT) ? 0 : err;
}

int ek_os_thread_state(int tid)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    const os_thread_t *thrd = os_thread_lookup_locked(tid);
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
        os_timeout_defer_begin_locked();
        os_mutex_on_thread_cancel_wait_locked(thrd);
        os_waitq_wake_thread_locked(thrd, -EINTR);
        os_sched_reschedule_locked();
        os_timeout_defer_end_locked();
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

    bool is_self = (thrd == os_sched_current_thread());
    if (!is_self && thrd->sched.sched_lock)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    _thread_terminate_locked(thrd, (void *)(intptr_t)-ECANCELED);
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
    if (!err)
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

int ek_os_thread_snapshot(ek_os_thread_info_t *out, size_t max_cnt, uint64_t *total_time)
{
    if (out && !max_cnt) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

#    if EKCFG_OS_KERNEL_STATS == 1
    uint64_t now = os_timeout_now();
    const os_thread_t *cur = os_sched_current_thread();
    if (total_time)
    {
        *total_time = (now > g_stats_start_time) ? (now - g_stats_start_time) : 0ULL;
    }
#    else
    if (total_time) *total_time = 0ULL;
#    endif

    size_t cnt = 0U;
    for (size_t i = 0U; i < EKCFG_OS_THREADS_MAX; i++)
    {
        const os_thread_t *thrd = s_all_threads[i].thrd;
        if (!thrd || thrd->sched.state == EK_OS_THREAD_UNUSED) continue;

        if (out)
        {
            if (cnt >= max_cnt) break;

            ek_os_thread_info_t *info = &out[cnt];
            info->tid = thrd->tid;
            memcpy(info->name, thrd->name, sizeof(info->name));
            info->state = thrd->sched.state;
            info->prio = thrd->sched.prio;
            info->base_prio = thrd->sched.base_prio;
            info->stack_size = thrd->stack.size;
#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
            info->stack_used = thrd->debug.high_water_mark;
#    endif
#    if EKCFG_OS_KERNEL_STATS == 1
            uint64_t rt = thrd->debug.run_time;
            if (thrd == cur && now > g_switch_time) rt += now - g_switch_time;
            info->run_time = rt;
#    endif
        }
        cnt++;
    }

    ek_os_kernel_spin_unlock(flags);

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    // 解锁后逐个刷新精确魔数高水位，避免在单次全局关中断里线性扫完全部线程的栈
    if (out)
    {
        for (size_t i = 0U; i < cnt; i++)
        {
            size_t used = 0U;
            if (!ek_os_thread_stack_high_water_mark(out[i].tid, &used, NULL))
            {
                out[i].stack_used = used;
            }
        }
    }
#    endif

    return (int)cnt;
}

#endif /* EKCFG_OS == 1 */
