/**
 * @file posix_priv.h
 * @brief POSIX 适配层内部共享辅助声明（时间换算、优先级映射、状态枚举）
 * @author N1netyNine99
 */

#ifndef EK_POSIX_PRIV_H
#define EK_POSIX_PRIV_H

#include "ek/conf_internal.h"

#if EKCFG_POSIX == 1

#    include <errno.h>
#    include <stdbool.h>
#    include <stdint.h>
#    include <time.h>

#    include "ek/core/def.h"
#    include "ek/os/kernel.h"
#    include "ek/os/thread.h"

#    define EK_POSIX_OBJ_UNINIT    (0U)
#    define EK_POSIX_OBJ_INIT      (1U)
#    define EK_POSIX_OBJ_DESTROYED (2U)

#    define EK_POSIX_NSEC_PER_SEC  (1000000000LL)
#    define EK_POSIX_NSEC_PER_MSEC (1000000LL)
#    define EK_POSIX_NSEC_PER_USEC (1000LL)

/* POSIX 调度优先级范围：数值越大越高，保留 EKCFG_OS_THREAD_MIN_PRIO 给内核空闲线程 */
#    define EK_POSIX_PRIO_MIN (1)
#    define EK_POSIX_PRIO_MAX ((int)(EKCFG_OS_THREAD_MIN_PRIO))

static inline bool posix_prio_valid(int posix_prio)
{
    return (posix_prio >= EK_POSIX_PRIO_MIN) && (posix_prio <= EK_POSIX_PRIO_MAX);
}

static inline uint8_t posix_prio_to_ek(int posix_prio)
{
    if (posix_prio < EK_POSIX_PRIO_MIN) posix_prio = EK_POSIX_PRIO_MIN;
    if (posix_prio > EK_POSIX_PRIO_MAX) posix_prio = EK_POSIX_PRIO_MAX;
    return (uint8_t)(EK_POSIX_PRIO_MAX - posix_prio);
}

static inline int ek_prio_to_posix(uint8_t ek_prio)
{
    if ((int)ek_prio >= EK_POSIX_PRIO_MAX) return EK_POSIX_PRIO_MIN;
    return EK_POSIX_PRIO_MAX - (int)ek_prio;
}

static inline int posix_err_from_ek(int ret)
{
    return (ret < 0) ? -ret : 0;
}

static inline int posix_errno_ret(int ret)
{
    if (ret < 0)
    {
        errno = -ret;
        return -1;
    }
    return ret;
}

/**
 * @brief 校验 timespec 纳秒字段是否合法（[0, 999999999]）
 */
static inline bool posix_timespec_valid(const struct timespec *ts)
{
    return ts && (ts->tv_nsec >= 0L) && (ts->tv_nsec < EK_POSIX_NSEC_PER_SEC);
}

/**
 * @brief 将内核单调时间戳（ticks）换算为纳秒（抗 64 位乘法溢出）
 */
int64_t posix_ticks_to_ns(uint64_t ticks);

/**
 * @brief 将非负相对纳秒时长向上取整换算为内核时间基 ticks
 */
int64_t posix_ns_to_ticks_ceil(int64_t ns);

/**
 * @brief 获取指定时钟的当前纳秒时间戳（支持 CLOCK_MONOTONIC / CLOCK_REALTIME）
 * @return 0 成功，负 errno（-EINVAL）失败
 */
int posix_clock_now_ns(clockid_t clock_id, int64_t *out_ns);

/**
 * @brief 将 POSIX 绝对超时时刻换算为相对内核时间基 ticks
 * @param clock_id 时钟 ID（CLOCK_REALTIME 或 CLOCK_MONOTONIC）
 * @param abstime  绝对超时时刻
 * @param out_ticks 输出相对 ticks（已过期时输出 0）
 * @return 0 成功，负 errno（-EINVAL）失败
 */
int posix_abstime_to_timeout(clockid_t clock_id, const struct timespec *abstime, int64_t *out_ticks);

#    if EKCFG_POSIX_PTHREAD == 1
#        include <pthread.h>

/**
 * @brief 确保 pthread_mutex_t（含 PTHREAD_MUTEX_INITIALIZER 静态对象）已完成初始化
 */
int posix_mutex_ensure_init(pthread_mutex_t *mutex);
#    endif

#endif /* EKCFG_POSIX == 1 */

#endif /* EK_POSIX_PRIV_H */
