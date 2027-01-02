/**
 * @file posix_timer.c
 * @brief POSIX 定时器实现（基于 ek_os_timer + 懒创建专用 ek_os_workq 派发 SIGEV_THREAD）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_TIMER == 1)

#    include <limits.h>
#    include <signal.h>
#    include <string.h>

#    include "ek/os/timer.h"
#    include "ek/os/workq.h"

#    define TIMER_SLOT_MASK (0xFFUL)
#    define TIMER_MAKE(gen, slot) \
        ((timer_t)((((unsigned long)(gen)) << 8UL) | ((unsigned long)(slot) & TIMER_SLOT_MASK)))
#    define TIMER_SLOT(id) ((uint32_t)((unsigned long)(id) & TIMER_SLOT_MASK))
#    define TIMER_GEN(id)  ((uint16_t)(((unsigned long)(id)) >> 8UL))

typedef struct
{
    bool used;
    bool deleting;
    bool self_delete;
    uint16_t gen;
    clockid_t clock_id;
    int notify;
    void (*notify_fn)(union sigval);
    union sigval notify_val;
    int64_t period_ticks;
    int pending_overrun;
    int last_overrun;
    ek_os_timer_t *os_timer;
    ek_os_work_t work;
    EK_OS_TIMER_STATIC_BUF(os_timer_buf);
} posix_timer_slot_t;

static posix_timer_slot_t s_timers[EKCFG_POSIX_TIMERS_MAX];

static EK_OS_WORKQ_STATIC_BUF(s_timer_wq_buf, EKCFG_POSIX_TIMER_WORKQ_STACK);
static ek_os_workq_t *s_timer_wq;

static int _timer_wq_ensure_init(void)
{
    if (__atomic_load_n(&s_timer_wq, __ATOMIC_ACQUIRE)) return 0;

    bool locked = ek_os_kernel_sched_lock() > 0;
    if (!s_timer_wq)
    {
        uint8_t prio = (uint8_t)EK_MIN((uint32_t)2U, (uint32_t)EKCFG_OS_THREAD_MIN_PRIO - 1U);
        ek_os_workq_t *wq = ek_os_workq_create_static(s_timer_wq_buf, sizeof(s_timer_wq_buf), "posix_tmr", prio);
        if (ek_is_err(wq))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return ek_ptr_err(wq);
        }
        __atomic_store_n(&s_timer_wq, wq, __ATOMIC_RELEASE);
    }
    if (locked) ek_os_kernel_sched_unlock();
    return 0;
}

static void _ticks_to_timespec(int64_t ticks, struct timespec *ts)
{
    if (ticks <= 0)
    {
        ts->tv_sec = 0;
        ts->tv_nsec = 0L;
        return;
    }

    int64_t ns = posix_ticks_to_ns((uint64_t)ticks);
    ts->tv_sec = (time_t)(ns / EK_POSIX_NSEC_PER_SEC);
    ts->tv_nsec = (long)(ns % EK_POSIX_NSEC_PER_SEC);
}

static int _timespec_to_rel_ticks(const struct timespec *ts, int64_t *out_ticks)
{
    if (!posix_timespec_valid(ts) || (ts->tv_sec < 0)) return -EINVAL;

    if (!ts->tv_sec && !ts->tv_nsec)
    {
        *out_ticks = 0;
        return 0;
    }

    int64_t rel_ns;
    if ((int64_t)ts->tv_sec >= (INT64_MAX / EK_POSIX_NSEC_PER_SEC))
    {
        rel_ns = INT64_MAX;
    }
    else
    {
        rel_ns = (int64_t)ts->tv_sec * EK_POSIX_NSEC_PER_SEC + (int64_t)ts->tv_nsec;
    }

    *out_ticks = posix_ns_to_ticks_ceil(rel_ns);
    if (!*out_ticks) *out_ticks = 1;
    return 0;
}

static void _timer_work_cb(ek_os_work_t *work)
{
    posix_timer_slot_t *slot = EK_CONTAINER_OF(work, posix_timer_slot_t, work);

    uint32_t flags = ek_os_kernel_spin_lock();
    if (!slot->used || slot->deleting || (slot->notify != SIGEV_THREAD) || !slot->notify_fn)
    {
        ek_os_kernel_spin_unlock(flags);
        return;
    }

    void (*fn)(union sigval) = slot->notify_fn;
    union sigval val = slot->notify_val;
    slot->last_overrun = slot->pending_overrun;
    slot->pending_overrun = 0;
    ek_os_kernel_spin_unlock(flags);

    fn(val);

    /* 若回调内部调用了 timer_delete() 自删，在此处安全归还槽位 */
    flags = ek_os_kernel_spin_lock();
    if (slot->self_delete)
    {
        slot->self_delete = false;
        slot->deleting = false;
        slot->used = false;
    }
    ek_os_kernel_spin_unlock(flags);
}

static void _timer_isr_cb(ek_os_timer_t *os_timer, void *arg)
{
    __EK_UNUSED(os_timer);
    posix_timer_slot_t *slot = (posix_timer_slot_t *)arg;
    if (!slot || !slot->used || slot->deleting) return;

    if (slot->notify == SIGEV_THREAD)
    {
        ek_os_workq_t *wq = __atomic_load_n(&s_timer_wq, __ATOMIC_ACQUIRE);
        if (!wq) return;

        int err = ek_os_workq_submit(wq, &slot->work);
        if (err == -EBUSY)
        {
            if (slot->pending_overrun < INT_MAX) slot->pending_overrun++;
        }
    }
}

static posix_timer_slot_t *_timer_lookup_locked(timer_t timerid)
{
    uint32_t idx = TIMER_SLOT(timerid);
    uint16_t gen = TIMER_GEN(timerid);
    if ((idx >= (uint32_t)EKCFG_POSIX_TIMERS_MAX) || !gen) return NULL;

    posix_timer_slot_t *slot = &s_timers[idx];
    if (!slot->used || slot->deleting || (slot->gen != gen)) return NULL;
    return slot;
}

int timer_create(clockid_t clock_id, struct sigevent *__restrict evp, timer_t *__restrict timerid)
{
    if (!timerid || ((clock_id != CLOCK_MONOTONIC) && (clock_id != CLOCK_REALTIME)))
    {
        errno = EINVAL;
        return -1;
    }

    int notify = SIGEV_NONE;
    void (*notify_fn)(union sigval) = NULL;
    union sigval notify_val;
    memset(&notify_val, 0, sizeof(notify_val));

    if (evp)
    {
        notify = evp->sigev_notify;
        if (notify == SIGEV_THREAD)
        {
            if (!evp->sigev_notify_function)
            {
                errno = EINVAL;
                return -1;
            }
            notify_fn = evp->sigev_notify_function;
            notify_val = evp->sigev_value;

            int wq_err = _timer_wq_ensure_init();
            if (wq_err < 0) return posix_errno_ret(wq_err);
        }
        else if (notify == SIGEV_SIGNAL)
        {
            errno = ENOTSUP;
            return -1;
        }
        else if (notify != SIGEV_NONE)
        {
            errno = EINVAL;
            return -1;
        }
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    posix_timer_slot_t *slot = NULL;
    uint32_t idx = 0U;
    for (uint32_t i = 0U; i < (uint32_t)EKCFG_POSIX_TIMERS_MAX; i++)
    {
        if (!s_timers[i].used)
        {
            slot = &s_timers[i];
            idx = i;
            slot->used = true;
            slot->deleting = false;
            slot->self_delete = false;
            if (++slot->gen == 0U) slot->gen = 1U;
            break;
        }
    }
    ek_os_kernel_spin_unlock(flags);

    if (!slot)
    {
        errno = EAGAIN;
        return -1;
    }

    ek_os_timer_t *tmr = ek_os_timer_create_static(slot->os_timer_buf, sizeof(slot->os_timer_buf), _timer_isr_cb, slot);
    if (ek_is_err(tmr))
    {
        flags = ek_os_kernel_spin_lock();
        slot->used = false;
        ek_os_kernel_spin_unlock(flags);
        errno = -ek_ptr_err(tmr);
        return -1;
    }

    ek_os_work_init(&slot->work, _timer_work_cb);

    flags = ek_os_kernel_spin_lock();
    slot->clock_id = clock_id;
    slot->notify = notify;
    slot->notify_fn = notify_fn;
    slot->notify_val = notify_val;
    slot->period_ticks = 0;
    slot->pending_overrun = 0;
    slot->last_overrun = 0;
    slot->os_timer = tmr;
    timer_t id = TIMER_MAKE(slot->gen, idx);
    ek_os_kernel_spin_unlock(flags);

    *timerid = id;
    return 0;
}

int timer_delete(timer_t timerid)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    posix_timer_slot_t *slot = _timer_lookup_locked(timerid);
    if (!slot)
    {
        ek_os_kernel_spin_unlock(flags);
        errno = EINVAL;
        return -1;
    }

    slot->deleting = true;
    ek_os_timer_t *tmr = slot->os_timer;
    slot->os_timer = NULL;
    ek_os_kernel_spin_unlock(flags);

    if (tmr) ek_os_timer_destroy(tmr);

    bool self_cb = false;
    if (slot->notify == SIGEV_THREAD)
    {
        int cerr = ek_os_workq_cancel_sync(&slot->work, EK_OS_FOREVER);
        if (cerr == -EDEADLK)
        {
            ek_os_workq_cancel(&slot->work);
            flags = ek_os_kernel_spin_lock();
            slot->self_delete = true;
            ek_os_kernel_spin_unlock(flags);
            self_cb = true;
        }
    }

    if (!self_cb)
    {
        flags = ek_os_kernel_spin_lock();
        slot->deleting = false;
        slot->used = false;
        ek_os_kernel_spin_unlock(flags);
    }

    return 0;
}

static void _timer_read_current(posix_timer_slot_t *slot, struct itimerspec *out)
{
    if (!slot->os_timer || !ek_os_timer_is_running(slot->os_timer))
    {
        memset(out, 0, sizeof(*out));
        return;
    }

    uint64_t rem = ek_os_timer_remaining(slot->os_timer);
    _ticks_to_timespec((int64_t)rem, &out->it_value);
    _ticks_to_timespec(slot->period_ticks, &out->it_interval);
}

int timer_gettime(timer_t timerid, struct itimerspec *value)
{
    if (!value)
    {
        errno = EINVAL;
        return -1;
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    posix_timer_slot_t *slot = _timer_lookup_locked(timerid);
    if (!slot)
    {
        ek_os_kernel_spin_unlock(flags);
        errno = EINVAL;
        return -1;
    }

    ek_os_timer_t *tmr = slot->os_timer;
    int64_t period = slot->period_ticks;
    ek_os_kernel_spin_unlock(flags);

    if (!tmr || !ek_os_timer_is_running(tmr))
    {
        memset(value, 0, sizeof(*value));
        return 0;
    }

    uint64_t rem = ek_os_timer_remaining(tmr);
    _ticks_to_timespec((int64_t)rem, &value->it_value);
    _ticks_to_timespec(period, &value->it_interval);
    return 0;
}

int timer_settime(
    timer_t timerid, int flags_arg, const struct itimerspec *__restrict value, struct itimerspec *__restrict ovalue)
{
    if (!value || (flags_arg & ~TIMER_ABSTIME))
    {
        errno = EINVAL;
        return -1;
    }

    int64_t period_ticks = 0;
    int perr = _timespec_to_rel_ticks(&value->it_interval, &period_ticks);
    if (perr < 0) return posix_errno_ret(perr);

    bool disarm = (!value->it_value.tv_sec && !value->it_value.tv_nsec);
    if (!disarm && !posix_timespec_valid(&value->it_value))
    {
        errno = EINVAL;
        return -1;
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    posix_timer_slot_t *slot = _timer_lookup_locked(timerid);
    if (!slot)
    {
        ek_os_kernel_spin_unlock(flags);
        errno = EINVAL;
        return -1;
    }

    clockid_t clk = slot->clock_id;
    ek_os_timer_t *tmr = slot->os_timer;
    ek_os_kernel_spin_unlock(flags);

    if (ovalue) _timer_read_current(slot, ovalue);

    if (disarm)
    {
        int ret = ek_os_timer_stop(tmr);
        if (ret < 0) return posix_errno_ret(ret);

        flags = ek_os_kernel_spin_lock();
        slot->period_ticks = 0;
        slot->pending_overrun = 0;
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    int64_t duration_ticks = 0;
    if (flags_arg & TIMER_ABSTIME)
    {
        int err = posix_abstime_to_timeout(clk, &value->it_value, &duration_ticks);
        if (err < 0) return posix_errno_ret(err);
    }
    else
    {
        int err = _timespec_to_rel_ticks(&value->it_value, &duration_ticks);
        if (err < 0) return posix_errno_ret(err);
    }

    flags = ek_os_kernel_spin_lock();
    slot->period_ticks = period_ticks;
    slot->pending_overrun = 0;
    slot->last_overrun = 0;
    ek_os_kernel_spin_unlock(flags);

    int ret = ek_os_timer_start(tmr, duration_ticks, period_ticks);
    return posix_errno_ret(ret);
}

int timer_getoverrun(timer_t timerid)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    posix_timer_slot_t *slot = _timer_lookup_locked(timerid);
    if (!slot)
    {
        ek_os_kernel_spin_unlock(flags);
        errno = EINVAL;
        return -1;
    }

    int ovr = slot->last_overrun;
    ek_os_kernel_spin_unlock(flags);
    return ovr;
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_TIMER == 1) */
