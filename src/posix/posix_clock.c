/**
 * @file posix_clock.c
 * @brief POSIX 时钟、时间换算与休眠接口实现
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if EKCFG_POSIX == 1

#    include <unistd.h>
#    include <limits.h>

static int64_t s_realtime_offset_ns;

int64_t posix_ticks_to_ns(uint64_t ticks)
{
    uint64_t hz = (uint64_t)EKCFG_OS_KERNEL_TIMEBASE_HZ;
    uint64_t sec = ticks / hz;
    uint64_t rem = ticks % hz;
    uint64_t ns;

    if (rem <= (UINT64_MAX / (uint64_t)EK_POSIX_NSEC_PER_SEC))
    {
        ns = (rem * (uint64_t)EK_POSIX_NSEC_PER_SEC) / hz;
    }
    else
    {
        ns = (rem / hz) * (uint64_t)EK_POSIX_NSEC_PER_SEC;
    }

    if (sec >= (uint64_t)(INT64_MAX / EK_POSIX_NSEC_PER_SEC))
    {
        return INT64_MAX;
    }

    return (int64_t)(sec * (uint64_t)EK_POSIX_NSEC_PER_SEC + ns);
}

int64_t posix_ns_to_ticks_ceil(int64_t ns)
{
    if (ns <= 0) return 0;

    uint64_t hz = (uint64_t)EKCFG_OS_KERNEL_TIMEBASE_HZ;
    uint64_t sec = (uint64_t)ns / (uint64_t)EK_POSIX_NSEC_PER_SEC;
    uint64_t rem_ns = (uint64_t)ns % (uint64_t)EK_POSIX_NSEC_PER_SEC;

    if (sec >= ((uint64_t)INT64_MAX / hz))
    {
        return INT64_MAX;
    }

    uint64_t ticks_sec = sec * hz;
    uint64_t ticks_rem;
    if (hz <= ((UINT64_MAX - (uint64_t)(EK_POSIX_NSEC_PER_SEC - 1LL)) / (uint64_t)EK_POSIX_NSEC_PER_SEC))
    {
        ticks_rem = (rem_ns * hz + (uint64_t)(EK_POSIX_NSEC_PER_SEC - 1LL)) / (uint64_t)EK_POSIX_NSEC_PER_SEC;
    }
    else
    {
        ticks_rem = ((rem_ns + 999ULL) / 1000ULL) * (hz / 1000000ULL);
    }

    if (ticks_rem > ((uint64_t)INT64_MAX - ticks_sec))
    {
        return INT64_MAX;
    }

    return (int64_t)(ticks_sec + ticks_rem);
}

int posix_clock_now_ns(clockid_t clock_id, int64_t *out_ns)
{
    if (!out_ns) return -EINVAL;

    int64_t mono_ns = posix_ticks_to_ns(ek_os_kernel_time());

    if (clock_id == CLOCK_MONOTONIC)
    {
        *out_ns = mono_ns;
        return 0;
    }

    if (clock_id == CLOCK_REALTIME)
    {
        uint32_t flags = ek_os_kernel_spin_lock();
        int64_t off = s_realtime_offset_ns;
        ek_os_kernel_spin_unlock(flags);
        *out_ns = mono_ns + off;
        return 0;
    }

    return -EINVAL;
}

int posix_abstime_to_timeout(clockid_t clock_id, const struct timespec *abstime, int64_t *out_ticks)
{
    if (!out_ticks || !posix_timespec_valid(abstime)) return -EINVAL;

    int64_t now_ns = 0;
    int err = posix_clock_now_ns(clock_id, &now_ns);
    if (err < 0) return err;

    if (abstime->tv_sec < 0)
    {
        *out_ticks = 0;
        return 0;
    }

    int64_t target_ns;
    if ((int64_t)abstime->tv_sec >= (INT64_MAX / EK_POSIX_NSEC_PER_SEC))
    {
        target_ns = INT64_MAX;
    }
    else
    {
        target_ns = (int64_t)abstime->tv_sec * EK_POSIX_NSEC_PER_SEC + (int64_t)abstime->tv_nsec;
    }

    if (target_ns <= now_ns)
    {
        *out_ticks = 0;
        return 0;
    }

    *out_ticks = posix_ns_to_ticks_ceil(target_ns - now_ns);
    return 0;
}

#    if EKCFG_POSIX_CLOCK == 1

static void _ns_to_timespec(int64_t ns, struct timespec *ts)
{
    if (ns < 0) ns = 0;
    ts->tv_sec = (time_t)(ns / EK_POSIX_NSEC_PER_SEC);
    ts->tv_nsec = (long)(ns % EK_POSIX_NSEC_PER_SEC);
}

int clock_getres(clockid_t clock_id, struct timespec *res)
{
    if ((clock_id != CLOCK_MONOTONIC) && (clock_id != CLOCK_REALTIME))
    {
        errno = EINVAL;
        return -1;
    }

    if (res)
    {
        int64_t tick_ns = posix_ticks_to_ns(1ULL);
        if (tick_ns <= 0) tick_ns = 1;
        _ns_to_timespec(tick_ns, res);
    }

    return 0;
}

int clock_gettime(clockid_t clock_id, struct timespec *tp)
{
    if (!tp)
    {
        errno = EINVAL;
        return -1;
    }

    int64_t now_ns = 0;
    int err = posix_clock_now_ns(clock_id, &now_ns);
    if (err < 0)
    {
        errno = -err;
        return -1;
    }

    _ns_to_timespec(now_ns, tp);
    return 0;
}

int clock_settime(clockid_t clock_id, const struct timespec *tp)
{
    if ((clock_id != CLOCK_REALTIME) || !posix_timespec_valid(tp) || (tp->tv_sec < 0))
    {
        errno = EINVAL;
        return -1;
    }

    if ((int64_t)tp->tv_sec >= (INT64_MAX / EK_POSIX_NSEC_PER_SEC))
    {
        errno = EINVAL;
        return -1;
    }

    int64_t target_ns = (int64_t)tp->tv_sec * EK_POSIX_NSEC_PER_SEC + (int64_t)tp->tv_nsec;
    int64_t mono_ns = posix_ticks_to_ns(ek_os_kernel_time());

    uint32_t flags = ek_os_kernel_spin_lock();
    s_realtime_offset_ns = target_ns - mono_ns;
    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int clock_nanosleep(clockid_t clock_id, int flags, const struct timespec *rqtp, struct timespec *rmtp)
{
    if ((clock_id != CLOCK_MONOTONIC) && (clock_id != CLOCK_REALTIME))
    {
        return EINVAL;
    }
    if ((flags & ~TIMER_ABSTIME) || !posix_timespec_valid(rqtp))
    {
        return EINVAL;
    }

    int64_t ticks = 0;
    int64_t end_ns = 0;
    bool is_abs = (flags & TIMER_ABSTIME) != 0;

    if (is_abs)
    {
        int err = posix_abstime_to_timeout(clock_id, rqtp, &ticks);
        if (err < 0) return -err;
    }
    else
    {
        if (rqtp->tv_sec < 0) return EINVAL;
        int64_t rel_ns;
        if ((int64_t)rqtp->tv_sec >= (INT64_MAX / EK_POSIX_NSEC_PER_SEC))
        {
            rel_ns = INT64_MAX;
        }
        else
        {
            rel_ns = (int64_t)rqtp->tv_sec * EK_POSIX_NSEC_PER_SEC + (int64_t)rqtp->tv_nsec;
        }

        if (rmtp)
        {
            int64_t now_ns = 0;
            posix_clock_now_ns(clock_id, &now_ns);
            end_ns = (rel_ns > (INT64_MAX - now_ns)) ? INT64_MAX : (now_ns + rel_ns);
        }
        ticks = posix_ns_to_ticks_ceil(rel_ns);
    }

    if (!ticks) return 0;

    int ret = ek_os_thread_sleep(ticks);
    if (ret == -EINTR)
    {
        if (!is_abs && rmtp)
        {
            int64_t now_ns = 0;
            posix_clock_now_ns(clock_id, &now_ns);
            int64_t rem_ns = (end_ns > now_ns) ? (end_ns - now_ns) : 0;
            _ns_to_timespec(rem_ns, rmtp);
        }
        return EINTR;
    }

    return posix_err_from_ek(ret);
}

int nanosleep(const struct timespec *rqtp, struct timespec *rmtp)
{
    int err = clock_nanosleep(CLOCK_MONOTONIC, 0, rqtp, rmtp);
    if (err)
    {
        errno = err;
        return -1;
    }
    return 0;
}

unsigned int sleep(unsigned int seconds)
{
    if (!seconds) return 0U;

    struct timespec req = { .tv_sec = (time_t)seconds, .tv_nsec = 0L };
    struct timespec rem = { 0, 0 };
    if (!nanosleep(&req, &rem)) return 0U;

    if (errno == EINTR)
    {
        unsigned int left = (rem.tv_sec > 0) ? (unsigned int)rem.tv_sec : 0U;
        if (rem.tv_nsec > 0L) left++;
        return (left > seconds) ? seconds : left;
    }

    return seconds;
}

int usleep(useconds_t usec)
{
    if (!usec) return 0;

    struct timespec req = {
        .tv_sec = (time_t)(usec / 1000000U),
        .tv_nsec = (long)((usec % 1000000U) * 1000U),
    };
    return nanosleep(&req, NULL);
}

#    endif /* EKCFG_POSIX_CLOCK == 1 */

#endif /* EKCFG_POSIX == 1 */
