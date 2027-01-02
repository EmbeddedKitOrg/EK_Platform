/**
 * @file posix_sched.c
 * @brief POSIX 调度接口实现 (<sched.h>)
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <sched.h>

static inline bool _policy_valid(int policy)
{
    return (policy == SCHED_OTHER) || (policy == SCHED_FIFO) || (policy == SCHED_RR);
}

static inline int _default_policy(void)
{
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    return SCHED_RR;
#    else
    return SCHED_FIFO;
#    endif
}

int sched_yield(void)
{
    int ret = ek_os_thread_yield();
    return posix_errno_ret(ret);
}

int sched_get_priority_min(int policy)
{
    if (!_policy_valid(policy))
    {
        errno = EINVAL;
        return -1;
    }
    return EK_POSIX_PRIO_MIN;
}

int sched_get_priority_max(int policy)
{
    if (!_policy_valid(policy))
    {
        errno = EINVAL;
        return -1;
    }
    return EK_POSIX_PRIO_MAX;
}

int sched_getscheduler(pid_t pid)
{
    if (pid < 0)
    {
        errno = EINVAL;
        return -1;
    }

    int tid = pid ? (int)pid : ek_os_kernel_current_tid();
    uint8_t ek_prio = 0U;
    int ret = ek_os_thread_get_prio(tid, &ek_prio);
    if (ret < 0)
    {
        errno = -ret;
        return -1;
    }

    return _default_policy();
}

int sched_setscheduler(pid_t pid, int policy, const struct sched_param *param)
{
    if ((pid < 0) || !_policy_valid(policy) || !param || !posix_prio_valid(param->sched_priority))
    {
        errno = EINVAL;
        return -1;
    }

    int tid = pid ? (int)pid : ek_os_kernel_current_tid();
    int ret = ek_os_thread_set_prio(tid, posix_prio_to_ek(param->sched_priority));
    if (ret < 0)
    {
        errno = -ret;
        return -1;
    }

    return _default_policy();
}

int sched_getparam(pid_t pid, struct sched_param *param)
{
    if ((pid < 0) || !param)
    {
        errno = EINVAL;
        return -1;
    }

    int tid = pid ? (int)pid : ek_os_kernel_current_tid();
    uint8_t ek_prio = 0U;
    int ret = ek_os_thread_get_prio(tid, &ek_prio);
    if (ret < 0)
    {
        errno = -ret;
        return -1;
    }

    param->sched_priority = ek_prio_to_posix(ek_prio);
    return 0;
}

int sched_setparam(pid_t pid, const struct sched_param *param)
{
    if ((pid < 0) || !param || !posix_prio_valid(param->sched_priority))
    {
        errno = EINVAL;
        return -1;
    }

    int tid = pid ? (int)pid : ek_os_kernel_current_tid();
    int ret = ek_os_thread_set_prio(tid, posix_prio_to_ek(param->sched_priority));
    return posix_errno_ret(ret);
}

int sched_rr_get_interval(pid_t pid, struct timespec *interval)
{
    if ((pid < 0) || !interval)
    {
        errno = EINVAL;
        return -1;
    }

    if (pid)
    {
        uint8_t ek_prio = 0U;
        int ret = ek_os_thread_get_prio((int)pid, &ek_prio);
        if (ret < 0)
        {
            errno = -ret;
            return -1;
        }
    }

#    if EKCFG_OS_KERNEL_TIMESLICE == 1
    uint64_t ms = (uint64_t)EKCFG_OS_KERNEL_TIMESLICE_MS;
    interval->tv_sec = (time_t)(ms / 1000ULL);
    interval->tv_nsec = (long)((ms % 1000ULL) * 1000000ULL);
#    else
    interval->tv_sec = 0;
    interval->tv_nsec = 0L;
#    endif
    return 0;
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
