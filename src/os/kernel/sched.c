/**
 * @file sched.c
 * @brief RTOS 优先级位图调度器、线程状态机与时间片轮转实现
 * @author N1netyNine99
 */

#include "ek/os/kernel.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/def.h"

static_assert(EKCFG_OS_THREAD_MIN_PRIO < 32, "EKCFG_OS_THREAD_MIN_PRIO must be < 32");
static_assert(offsetof(os_thread_t, arch.sp) == 0, "arch.sp must be at offset 0");
#    if EKCFG_OS_TLS == 1
static_assert(offsetof(os_thread_t, arch.tls) == sizeof(uintptr_t), "arch.tls must follow arch.sp");
#    endif

static ek_list_node_t s_ready_thrds[EKCFG_OS_THREAD_MIN_PRIO + 1];
static uint32_t s_ready_bitmap;
static ek_list_node_t s_suspend_thrds = EK_LIST_HEAD_INIT(s_suspend_thrds);
static bool s_sched_inited;

os_thread_t *g_next_thrd;
os_thread_t *g_cur_thrd;

// 调度器内部视角下的逻辑当前运行线程（若已裁决待 PendSV 切入的 g_next_thrd 则优先返回它）
static inline os_thread_t *_sched_active_thread_locked(void)
{
    return g_next_thrd ? g_next_thrd : g_cur_thrd;
}

static inline void _sched_ensure_init(void)
{
    if (s_sched_inited) return;

    for (uint32_t i = 0U; i <= (uint32_t)EKCFG_OS_THREAD_MIN_PRIO; i++)
    {
        ek_list_init(&s_ready_thrds[i]);
    }
    s_sched_inited = true;
}

static inline void _clear_ready_bit(uint8_t prio)
{
    if (ek_list_is_empty(&s_ready_thrds[prio]))
    {
        s_ready_bitmap &= ~(1UL << prio);
    }
}

#    if EKCFG_OS_KERNEL_TIMESLICE == 1

static os_timeout_t s_slice_timer = {
    .node = EK_LIST_HEAD_INIT(s_slice_timer.node),
    .cb = NULL,
    .deadline = OS_TIMEOUT_NONE,
};

// 判断目标运行线程是否满足同优先级时间片轮转条件
static inline bool _valid_for_slice(const os_thread_t *thrd)
{
    if (!thrd || thrd->sched.state != EK_OS_THREAD_RUNNING) return false;
#        if EKCFG_OS_KERNEL_TIMESLICE_PRIO > 0
    if (thrd->sched.prio < (uint8_t)EKCFG_OS_KERNEL_TIMESLICE_PRIO) return false;
#        endif
    return (s_ready_bitmap & (1UL << thrd->sched.prio)) != 0UL;
}

static void _timeslice_timeout_cb(os_timeout_t *t, uint64_t now)
{
    __EK_UNUSED(t);
    __EK_UNUSED(now);

    os_thread_t *cur = _sched_active_thread_locked();
    if (!cur || cur->sched.state != EK_OS_THREAD_RUNNING) return;

    // 调度器锁期间先清零时间片，待 ek_os_kernel_sched_unlock() 归零时延迟让出
    if (cur->sched.sched_lock)
    {
        cur->sched.time_slice = 0U;
    }
    else if (_valid_for_slice(cur))
    {
        os_sched_yield_locked();
    }
}

// 统一收敛当前运行线程的时间片闹钟状态（幂等）
static void _timeslice_sync_locked(void)
{
    os_thread_t *cur = _sched_active_thread_locked();
    if (_valid_for_slice(cur))
    {
        if (!os_timeout_is_active_locked(&s_slice_timer) && cur->sched.time_slice)
        {
            os_timeout_add_locked(&s_slice_timer, (int64_t)cur->sched.time_slice, _timeslice_timeout_cb);
        }
    }
    else
    {
        os_timeout_abort_locked(&s_slice_timer);
    }
}

#    else

static inline void _timeslice_sync_locked(void)
{
}

#    endif /* EKCFG_OS_KERNEL_TIMESLICE == 1 */

static os_thread_t *_pick_next_thread_locked(void)
{
    if (!s_ready_bitmap)
    {
        return g_cur_thrd;
    }

    int prio = __builtin_ctz(s_ready_bitmap);
    ek_list_node_t *node = ek_list_get_first(&s_ready_thrds[prio]);
    os_thread_t *thrd = EK_CONTAINER_OF(node, os_thread_t, sched_link.state_node);

    thrd->sched.state = EK_OS_THREAD_RUNNING;
    ek_list_remove(&thrd->sched_link.state_node);
    _clear_ready_bit(thrd->sched.prio);

    return thrd;
}

static void _dispatch_next_locked(void)
{
    g_next_thrd = _pick_next_thread_locked();

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    if (_valid_for_slice(g_next_thrd) && !g_next_thrd->sched.time_slice)
    {
        g_next_thrd->sched.time_slice = TIMESLICE_TICKS;
    }
#    endif
    _timeslice_sync_locked();
}

void os_sched_init(void)
{
    _sched_ensure_init();
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    os_timeout_node_init(&s_slice_timer);
#    endif
}

void os_sched_start_first_locked(void)
{
    _sched_ensure_init();
    g_cur_thrd = _pick_next_thread_locked();
    g_next_thrd = g_cur_thrd;

#    if EKCFG_OS_KERNEL_STATS == 1
    g_switch_time = os_timeout_now();
    g_stats_start_time = g_switch_time;
#    endif

    _timeslice_sync_locked();
}

void os_sched_ready_locked(os_thread_t *thrd)
{
    if (!thrd || thrd->sched.state == EK_OS_THREAD_DEAD) return;

    _sched_ensure_init();
    os_timeout_abort_locked(&thrd->sched_link.timeout);

    thrd->sched.state = EK_OS_THREAD_READY;
    ek_list_remove(&thrd->sched_link.state_node);
    ek_list_insert_tail(&s_ready_thrds[thrd->sched.prio], &thrd->sched_link.state_node);
    s_ready_bitmap |= (1UL << thrd->sched.prio);

    _timeslice_sync_locked();
}

void os_sched_block_locked(os_thread_t *thrd, int64_t timeout, os_timeout_cb_t timeout_cb)
{
    if (!thrd) return;

    _sched_ensure_init();
    uint8_t prev_state = thrd->sched.state;
    thrd->sched.state = EK_OS_THREAD_BLOCK;

    if (prev_state != EK_OS_THREAD_BLOCK)
    {
        ek_list_remove(&thrd->sched_link.state_node);
        if (prev_state == EK_OS_THREAD_READY) _clear_ready_bit(thrd->sched.prio);
    }

    if (timeout >= 0)
    {
        os_timeout_add_locked(&thrd->sched_link.timeout, timeout, timeout_cb);
    }
    else
    {
        os_timeout_abort_locked(&thrd->sched_link.timeout);
    }
}

void os_sched_unblock_locked(os_thread_t *thrd, int err)
{
    if (!thrd || thrd->sched.state != EK_OS_THREAD_BLOCK) return;

    os_timeout_defer_begin_locked();
    os_timeout_abort_locked(&thrd->sched_link.timeout);
    thrd->wait_err = err;
    os_sched_ready_locked(thrd);
    os_timeout_defer_end_locked();
}

void os_sched_suspend_locked(os_thread_t *thrd)
{
    if (!thrd) return;
    if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED ||
        thrd->sched.state == EK_OS_THREAD_SUSPEND)
    {
        return;
    }

    _sched_ensure_init();
    os_timeout_defer_begin_locked();

    uint8_t prev_state = thrd->sched.state;
    if (prev_state == EK_OS_THREAD_BLOCK)
    {
        os_timeout_abort_locked(&thrd->sched_link.timeout);
        thrd->wait_err = -EINTR;
    }

    thrd->sched.state = EK_OS_THREAD_SUSPEND;
    ek_list_remove(&thrd->sched_link.state_node);
    ek_list_insert_tail(&s_suspend_thrds, &thrd->sched_link.state_node);
    if (prev_state == EK_OS_THREAD_READY) _clear_ready_bit(thrd->sched.prio);

    _timeslice_sync_locked();
    os_timeout_defer_end_locked();
}

void os_sched_resume_locked(os_thread_t *thrd)
{
    if (thrd && thrd->sched.state == EK_OS_THREAD_SUSPEND)
    {
        os_sched_ready_locked(thrd);
    }
}

void os_sched_dead_locked(os_thread_t *thrd, void *retval)
{
    if (!thrd) return;
    if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED) return;

    _sched_ensure_init();
    os_timeout_defer_begin_locked();

    uint8_t prev_state = thrd->sched.state;
    if (prev_state == EK_OS_THREAD_BLOCK)
    {
        os_timeout_abort_locked(&thrd->sched_link.timeout);
    }

    thrd->retval = retval;
    thrd->sched.state = EK_OS_THREAD_DEAD;
    ek_list_remove(&thrd->sched_link.state_node);
    if (prev_state == EK_OS_THREAD_READY) _clear_ready_bit(thrd->sched.prio);

    _timeslice_sync_locked();
    os_timeout_defer_end_locked();
}

void os_sched_set_prio_locked(os_thread_t *thrd, uint8_t prio)
{
    if (!thrd) return;
    if (thrd->sched.state == EK_OS_THREAD_DEAD || thrd->sched.state == EK_OS_THREAD_UNUSED) return;

    uint8_t new_prio = EK_MIN(prio, (uint8_t)EKCFG_OS_THREAD_MIN_PRIO);
    if (thrd->sched.prio == new_prio) return;

    _sched_ensure_init();
    os_timeout_defer_begin_locked();

    uint8_t old_prio = thrd->sched.prio;
    thrd->sched.prio = new_prio;
    if (thrd->sched.state == EK_OS_THREAD_READY)
    {
        ek_list_remove(&thrd->sched_link.state_node);
        _clear_ready_bit(old_prio);
        ek_list_insert_tail(&s_ready_thrds[new_prio], &thrd->sched_link.state_node);
        s_ready_bitmap |= (1UL << new_prio);
    }

    _timeslice_sync_locked();
    os_timeout_defer_end_locked();
}

void os_sched_reschedule_locked(void)
{
    if (!g_cur_thrd) return;

    os_thread_t *cur = _sched_active_thread_locked();
    if (cur->sched.state == EK_OS_THREAD_RUNNING)
    {
        if (s_ready_bitmap && !cur->sched.sched_lock)
        {
            int highest_prio = __builtin_ctz(s_ready_bitmap);
            if ((uint8_t)highest_prio < cur->sched.prio)
            {
                os_timeout_defer_begin_locked();
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
                // 抢占前结算旧线程剩余时间片
                if (os_timeout_is_active_locked(&s_slice_timer))
                {
                    cur->sched.time_slice = (uint32_t)os_timeout_remaining_locked(&s_slice_timer);
                }
                os_timeout_abort_locked(&s_slice_timer);
#    endif
                os_sched_ready_locked(cur);
                _dispatch_next_locked();
                os_timeout_defer_end_locked();
                ek_arch_switch_yield();
            }
        }
        return;
    }

    // 当前线程已非运行态，切出并补满其下次时间片
    os_timeout_defer_begin_locked();
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    cur->sched.time_slice = TIMESLICE_TICKS;
    os_timeout_abort_locked(&s_slice_timer);
#    endif
    _dispatch_next_locked();
    os_timeout_defer_end_locked();

    if (g_next_thrd != g_cur_thrd)
    {
        ek_arch_switch_yield();
    }
}

void os_sched_yield_locked(void)
{
    os_thread_t *cur = _sched_active_thread_locked();
    if (!cur || cur->sched.state != EK_OS_THREAD_RUNNING || cur->sched.sched_lock) return;

    // 同优先级无人竞争时无需轮转，避免无谓 PendSV 往返
    if (!(s_ready_bitmap & (1UL << cur->sched.prio))) return;

    os_timeout_defer_begin_locked();
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    cur->sched.time_slice = TIMESLICE_TICKS;
    os_timeout_abort_locked(&s_slice_timer);
#    endif
    os_sched_ready_locked(cur);
    _dispatch_next_locked();
    os_timeout_defer_end_locked();
    ek_arch_switch_yield();
}

int ek_os_kernel_sched_lock(void)
{
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = g_cur_thrd;
    if (!cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }

    if (cur->sched.sched_lock < UINT8_MAX) cur->sched.sched_lock++;
    int depth = cur->sched.sched_lock;

    ek_os_kernel_spin_unlock(flags);
    return depth;
}

int ek_os_kernel_sched_unlock(void)
{
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_thread_t *cur = g_cur_thrd;
    if (!cur)
    {
        ek_os_kernel_spin_unlock(flags);
        return -ESRCH;
    }

    if (!cur->sched.sched_lock)
    {
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    cur->sched.sched_lock--;
    int depth = cur->sched.sched_lock;

    if (!depth)
    {
        os_sched_reschedule_locked();
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
        if (_sched_active_thread_locked() == cur && !cur->sched.time_slice)
        {
            if (_valid_for_slice(cur)) os_sched_yield_locked();
            else cur->sched.time_slice = TIMESLICE_TICKS;
        }
#    endif
    }

    ek_os_kernel_spin_unlock(flags);
    return depth;
}

#endif /* EKCFG_OS == 1 */
