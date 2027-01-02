/**
 * @file posix_pthread.c
 * @brief POSIX 线程属性、线程生命周期、调度、pthread_once 与常用 _np 扩展实现
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <string.h>
#    include <pthread.h>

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

/* ========================================================================
 * pthread_attr_*
 * ======================================================================== */

int pthread_attr_init(pthread_attr_t *attr)
{
    if (!attr) return EINVAL;

    memset(attr, 0, sizeof(*attr));
    attr->stackaddr = NULL;
    attr->stacksize = (size_t)EKCFG_POSIX_PTHREAD_DEFAULT_STACK;
    attr->schedparam.sched_priority = (EK_POSIX_PRIO_MIN + EK_POSIX_PRIO_MAX) / 2;
    attr->schedpolicy = _default_policy();
    attr->detachstate = PTHREAD_CREATE_JOINABLE;
    attr->inheritsched = PTHREAD_INHERIT_SCHED;
    attr->contentionscope = PTHREAD_SCOPE_SYSTEM;
    attr->initialized = 1U;
    return 0;
}

int pthread_attr_destroy(pthread_attr_t *attr)
{
    if (!attr || !attr->initialized) return EINVAL;

    attr->initialized = 0U;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t stacksize)
{
    if (!attr || !attr->initialized || (stacksize < (size_t)PTHREAD_STACK_MIN)) return EINVAL;

    attr->stacksize = stacksize;
    return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *stacksize)
{
    if (!attr || !attr->initialized || !stacksize) return EINVAL;

    *stacksize = attr->stacksize;
    return 0;
}

int pthread_attr_setstack(pthread_attr_t *attr, void *stackaddr, size_t stacksize)
{
    if (!attr || !attr->initialized || !stackaddr || (stacksize < (size_t)PTHREAD_STACK_MIN)) return EINVAL;

    attr->stackaddr = stackaddr;
    attr->stacksize = stacksize;
    return 0;
}

int pthread_attr_getstack(const pthread_attr_t *attr, void **stackaddr, size_t *stacksize)
{
    if (!attr || !attr->initialized || !stackaddr || !stacksize) return EINVAL;

    *stackaddr = attr->stackaddr;
    *stacksize = attr->stacksize;
    return 0;
}

int pthread_attr_setstackaddr(pthread_attr_t *attr, void *stackaddr)
{
    if (!attr || !attr->initialized || !stackaddr) return EINVAL;

    attr->stackaddr = stackaddr;
    return 0;
}

int pthread_attr_getstackaddr(const pthread_attr_t *attr, void **stackaddr)
{
    if (!attr || !attr->initialized || !stackaddr) return EINVAL;

    *stackaddr = attr->stackaddr;
    return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((detachstate != PTHREAD_CREATE_JOINABLE) && (detachstate != PTHREAD_CREATE_DETACHED)) return EINVAL;

    attr->detachstate = detachstate;
    return 0;
}

int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *detachstate)
{
    if (!attr || !attr->initialized || !detachstate) return EINVAL;

    *detachstate = attr->detachstate;
    return 0;
}

int pthread_attr_setschedparam(pthread_attr_t *attr, const struct sched_param *param)
{
    if (!attr || !attr->initialized || !param || !posix_prio_valid(param->sched_priority)) return EINVAL;

    attr->schedparam = *param;
    return 0;
}

int pthread_attr_getschedparam(const pthread_attr_t *attr, struct sched_param *param)
{
    if (!attr || !attr->initialized || !param) return EINVAL;

    *param = attr->schedparam;
    return 0;
}

int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy)
{
    if (!attr || !attr->initialized || !_policy_valid(policy)) return EINVAL;

    attr->schedpolicy = policy;
    return 0;
}

int pthread_attr_getschedpolicy(const pthread_attr_t *attr, int *policy)
{
    if (!attr || !attr->initialized || !policy) return EINVAL;

    *policy = attr->schedpolicy;
    return 0;
}

int pthread_attr_setinheritsched(pthread_attr_t *attr, int inheritsched)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((inheritsched != PTHREAD_EXPLICIT_SCHED) && (inheritsched != PTHREAD_INHERIT_SCHED)) return EINVAL;

    attr->inheritsched = inheritsched;
    return 0;
}

int pthread_attr_getinheritsched(const pthread_attr_t *attr, int *inheritsched)
{
    if (!attr || !attr->initialized || !inheritsched) return EINVAL;

    *inheritsched = attr->inheritsched;
    return 0;
}

int pthread_attr_setscope(pthread_attr_t *attr, int contentionscope)
{
    if (!attr || !attr->initialized) return EINVAL;
    if (contentionscope == PTHREAD_SCOPE_SYSTEM)
    {
        attr->contentionscope = contentionscope;
        return 0;
    }
    if (contentionscope == PTHREAD_SCOPE_PROCESS) return ENOTSUP;
    return EINVAL;
}

int pthread_attr_getscope(const pthread_attr_t *attr, int *contentionscope)
{
    if (!attr || !attr->initialized || !contentionscope) return EINVAL;

    *contentionscope = attr->contentionscope;
    return 0;
}

/* ========================================================================
 * 线程创建、退出、join、detach 与调度控制
 * ======================================================================== */

int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start_routine)(void *), void *arg)
{
    if (!thread || !start_routine) return EINVAL;

    size_t stacksize = (size_t)EKCFG_POSIX_PTHREAD_DEFAULT_STACK;
    void *stackaddr = NULL;
    int detachstate = PTHREAD_CREATE_JOINABLE;
    int inheritsched = PTHREAD_INHERIT_SCHED;
    int posix_prio = (EK_POSIX_PRIO_MIN + EK_POSIX_PRIO_MAX) / 2;

    if (attr)
    {
        if (!attr->initialized) return EINVAL;
        stacksize = attr->stacksize;
        stackaddr = attr->stackaddr;
        detachstate = attr->detachstate;
        inheritsched = attr->inheritsched;
        posix_prio = attr->schedparam.sched_priority;
    }

    uint8_t ek_prio;
    if (inheritsched == PTHREAD_INHERIT_SCHED)
    {
        uint8_t cur_prio = 0U;
        int cur_tid = ek_os_kernel_current_tid();
        if ((cur_tid > 0) && !ek_os_thread_get_prio(cur_tid, &cur_prio))
        {
            ek_prio = cur_prio;
        }
        else
        {
            ek_prio = posix_prio_to_ek(posix_prio);
        }
    }
    else
    {
        if (!posix_prio_valid(posix_prio)) return EINVAL;
        ek_prio = posix_prio_to_ek(posix_prio);
    }

    bool sched_locked = (detachstate == PTHREAD_CREATE_DETACHED) && (ek_os_kernel_sched_lock() > 0);

    int tid;
    if (stackaddr)
    {
        tid = ek_os_thread_create_static("pthread", start_routine, arg, ek_prio, stackaddr, stacksize);
    }
    else
    {
        tid = ek_os_thread_create("pthread", start_routine, arg, ek_prio, stacksize);
    }

    if (tid <= 0)
    {
        if (sched_locked) ek_os_kernel_sched_unlock();
        if ((tid == -ENOSPC) || (tid == -ENOMEM)) return EAGAIN;
        return posix_err_from_ek(tid);
    }

    *thread = (pthread_t)tid;

    if (detachstate == PTHREAD_CREATE_DETACHED)
    {
        ek_os_thread_detach(tid);
    }

    if (sched_locked) ek_os_kernel_sched_unlock();
    return 0;
}

void pthread_exit(void *retval)
{
    ek_os_thread_exit(retval);
}

int pthread_join(pthread_t thread, void **retval)
{
    for (;;)
    {
        int ret = ek_os_thread_join((int)thread, EK_OS_FOREVER, retval);
        if (ret == -EINTR) continue;
        if (ret == -EBUSY) return EINVAL;
        return posix_err_from_ek(ret);
    }
}

int pthread_tryjoin_np(pthread_t thread, void **retval)
{
    int ret = ek_os_thread_join((int)thread, 0, retval);
    if (ret == -EAGAIN) return EBUSY;
    if (ret == -EBUSY) return EINVAL;
    return posix_err_from_ek(ret);
}

int pthread_timedjoin_np(pthread_t thread, void **retval, const struct timespec *abstime)
{
    int64_t ticks = 0;
    int err = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
    if (err < 0) return -err;

    for (;;)
    {
        int ret = ek_os_thread_join((int)thread, ticks, retval);
        if (ret == -EINTR)
        {
            err = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
            if (err < 0) return -err;
            continue;
        }
        if (ret == -EAGAIN) return ETIMEDOUT;
        if (ret == -EBUSY) return EINVAL;
        return posix_err_from_ek(ret);
    }
}

int pthread_detach(pthread_t thread)
{
    int ret = ek_os_thread_detach((int)thread);
    return posix_err_from_ek(ret);
}

pthread_t pthread_self(void)
{
    int tid = ek_os_kernel_current_tid();
    return (tid > 0) ? (pthread_t)tid : (pthread_t)0;
}

int pthread_equal(pthread_t t1, pthread_t t2)
{
    return (t1 == t2) ? 1 : 0;
}

int pthread_getschedparam(pthread_t thread, int *policy, struct sched_param *param)
{
    if (!policy || !param) return EINVAL;

    uint8_t ek_prio = 0U;
    int ret = ek_os_thread_get_prio((int)thread, &ek_prio);
    if (ret < 0) return -ret;

    *policy = _default_policy();
    param->sched_priority = ek_prio_to_posix(ek_prio);
    return 0;
}

int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param *param)
{
    if (!_policy_valid(policy) || !param || !posix_prio_valid(param->sched_priority)) return EINVAL;

    int ret = ek_os_thread_set_prio((int)thread, posix_prio_to_ek(param->sched_priority));
    return posix_err_from_ek(ret);
}

int pthread_setschedprio(pthread_t thread, int prio)
{
    if (!posix_prio_valid(prio)) return EINVAL;

    int ret = ek_os_thread_set_prio((int)thread, posix_prio_to_ek(prio));
    return posix_err_from_ek(ret);
}

int pthread_setname_np(pthread_t thread, const char *name)
{
    if (!name) return EINVAL;
    if (strlen(name) >= (size_t)EKCFG_OS_THREAD_NAME_LEN) return ERANGE;

    int ret = ek_os_thread_set_name((int)thread, name);
    return posix_err_from_ek(ret);
}

int pthread_getname_np(pthread_t thread, char *name, size_t len)
{
    int ret = ek_os_thread_get_name((int)thread, name, len);
    return posix_err_from_ek(ret);
}

/* ========================================================================
 * pthread_once
 * ======================================================================== */

#    define ONCE_STATE_UNINIT      (0U)
#    define ONCE_STATE_IN_PROGRESS (1U)
#    define ONCE_STATE_DONE        (2U)

static EK_OS_MUTEX_STATIC_BUF(s_once_mtx_buf);
static EK_OS_CONDVAR_STATIC_BUF(s_once_cv_buf);
static ek_os_mutex_t *s_once_mtx;
static ek_os_condvar_t *s_once_cv;

static int _once_sync_ensure_init(void)
{
    if (__atomic_load_n(&s_once_cv, __ATOMIC_ACQUIRE)) return 0;

    bool locked = ek_os_kernel_sched_lock() > 0;
    if (!s_once_mtx)
    {
        ek_os_mutex_t *m = ek_os_mutex_create_static(s_once_mtx_buf, sizeof(s_once_mtx_buf));
        if (ek_is_err(m))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return ek_ptr_err(m);
        }
        s_once_mtx = m;
    }
    if (!s_once_cv)
    {
        ek_os_condvar_t *c = ek_os_condvar_create_static(s_once_cv_buf, sizeof(s_once_cv_buf));
        if (ek_is_err(c))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return ek_ptr_err(c);
        }
        __atomic_store_n(&s_once_cv, c, __ATOMIC_RELEASE);
    }
    if (locked) ek_os_kernel_sched_unlock();
    return 0;
}

int pthread_once(pthread_once_t *once_control, void (*init_routine)(void))
{
    if (!once_control || !init_routine) return EINVAL;

    if (__atomic_load_n(&once_control->state, __ATOMIC_ACQUIRE) == ONCE_STATE_DONE)
    {
        return 0;
    }

    if (!ek_os_kernel_is_running())
    {
        if (once_control->state == ONCE_STATE_UNINIT)
        {
            once_control->state = ONCE_STATE_IN_PROGRESS;
            init_routine();
            __atomic_store_n(&once_control->state, ONCE_STATE_DONE, __ATOMIC_RELEASE);
        }
        return 0;
    }

    int err = _once_sync_ensure_init();
    if (err < 0) return -err;

    ek_os_mutex_lock(s_once_mtx, EK_OS_FOREVER);

    while (once_control->state == ONCE_STATE_IN_PROGRESS)
    {
        ek_os_condvar_wait(s_once_cv, s_once_mtx, EK_OS_FOREVER);
    }

    if (once_control->state == ONCE_STATE_DONE)
    {
        ek_os_mutex_unlock(s_once_mtx);
        return 0;
    }

    once_control->state = ONCE_STATE_IN_PROGRESS;
    ek_os_mutex_unlock(s_once_mtx);

    /* 在不持全局锁的情况下执行 init_routine，天然支持嵌套调用其他 pthread_once */
    init_routine();

    ek_os_mutex_lock(s_once_mtx, EK_OS_FOREVER);
    __atomic_store_n(&once_control->state, ONCE_STATE_DONE, __ATOMIC_RELEASE);
    ek_os_condvar_broadcast(s_once_cv);
    ek_os_mutex_unlock(s_once_mtx);

    return 0;
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
