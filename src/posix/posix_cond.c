/**
 * @file posix_cond.c
 * @brief POSIX 条件变量实现（零堆分配内嵌 ek_os_condvar + PTHREAD_COND_INITIALIZER）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <string.h>
#    include <pthread.h>

int pthread_condattr_init(pthread_condattr_t *attr)
{
    if (!attr) return EINVAL;

    attr->clock_id = CLOCK_REALTIME;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->initialized = 1U;
    return 0;
}

int pthread_condattr_destroy(pthread_condattr_t *attr)
{
    if (!attr || !attr->initialized) return EINVAL;

    attr->initialized = 0U;
    return 0;
}

int pthread_condattr_setclock(pthread_condattr_t *attr, clockid_t clock_id)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((clock_id != CLOCK_REALTIME) && (clock_id != CLOCK_MONOTONIC)) return EINVAL;

    attr->clock_id = clock_id;
    return 0;
}

int pthread_condattr_getclock(const pthread_condattr_t *attr, clockid_t *clock_id)
{
    if (!attr || !attr->initialized || !clock_id) return EINVAL;

    *clock_id = attr->clock_id;
    return 0;
}

int pthread_condattr_setpshared(pthread_condattr_t *attr, int pshared)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((pshared != PTHREAD_PROCESS_PRIVATE) && (pshared != PTHREAD_PROCESS_SHARED)) return EINVAL;

    attr->pshared = pshared;
    return 0;
}

int pthread_condattr_getpshared(const pthread_condattr_t *attr, int *pshared)
{
    if (!attr || !attr->initialized || !pshared) return EINVAL;

    *pshared = attr->pshared;
    return 0;
}

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr)
{
    if (!cond) return EINVAL;

    clockid_t clock_id = CLOCK_REALTIME;
    if (attr)
    {
        if (!attr->initialized) return EINVAL;
        clock_id = attr->clock_id;
    }

    memset(cond, 0, sizeof(*cond));
    ek_os_condvar_t *cv = ek_os_condvar_create_static(cond->os.storage, sizeof(cond->os.storage));
    if (ek_is_err(cv)) return -ek_ptr_err(cv);

    cond->clock_id = clock_id;
    cond->handle = cv;
    __atomic_store_n(&cond->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
    return 0;
}

static int _cond_ensure_init(pthread_cond_t *cond)
{
    if (!cond) return EINVAL;

    uint8_t st = __atomic_load_n(&cond->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_INIT) return 0;
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;

    bool locked = ek_os_kernel_sched_lock() > 0;
    st = __atomic_load_n(&cond->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        ek_os_condvar_t *cv = ek_os_condvar_create_static(cond->os.storage, sizeof(cond->os.storage));
        if (ek_is_err(cv))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return -ek_ptr_err(cv);
        }
        if ((cond->clock_id != CLOCK_REALTIME) && (cond->clock_id != CLOCK_MONOTONIC))
        {
            cond->clock_id = CLOCK_REALTIME;
        }
        cond->handle = cv;
        __atomic_store_n(&cond->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
        st = EK_POSIX_OBJ_INIT;
    }
    if (locked) ek_os_kernel_sched_unlock();

    return (st == EK_POSIX_OBJ_INIT) ? 0 : EINVAL;
}

int pthread_cond_destroy(pthread_cond_t *cond)
{
    if (!cond) return EINVAL;

    uint8_t st = __atomic_load_n(&cond->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        __atomic_store_n(&cond->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
        return 0;
    }

    ek_os_condvar_destroy(cond->handle);
    cond->handle = NULL;
    __atomic_store_n(&cond->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
    return 0;
}

static int _cond_wait_common(pthread_cond_t *cond, pthread_mutex_t *mutex, int64_t timeout)
{
    int err = _cond_ensure_init(cond);
    if (err) return err;

    err = posix_mutex_ensure_init(mutex);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if ((cur_tid <= 0) || (mutex->owner_tid != cur_tid) || !mutex->depth) return EPERM;
    if (mutex->depth > 1U) return EDEADLK;

    /* 释放前先清空包装层持有信息，返回前若重新持有 mutex 再恢复 */
    mutex->owner_tid = 0;
    mutex->depth = 0U;

    int ret = ek_os_condvar_wait(cond->handle, mutex->handle, timeout);

    if (!ret || (ret == -ETIMEDOUT) || (ret == -EINTR))
    {
        mutex->owner_tid = cur_tid;
        mutex->depth = 1U;
    }

    /* POSIX 规定 pthread_cond_wait / timedwait 不应返回 EINTR，视为虚假唤醒返回 0 */
    if (ret == -EINTR) return 0;
    return posix_err_from_ek(ret);
}

int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex)
{
    return _cond_wait_common(cond, mutex, EK_OS_FOREVER);
}

int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const struct timespec *abstime)
{
    int err = _cond_ensure_init(cond);
    if (err) return err;

    int64_t ticks = 0;
    int cerr = posix_abstime_to_timeout(cond->clock_id, abstime, &ticks);
    if (cerr < 0) return -cerr;

    return _cond_wait_common(cond, mutex, ticks);
}

int pthread_cond_signal(pthread_cond_t *cond)
{
    int err = _cond_ensure_init(cond);
    if (err) return err;

    int ret = ek_os_condvar_signal(cond->handle);
    return posix_err_from_ek(ret);
}

int pthread_cond_broadcast(pthread_cond_t *cond)
{
    int err = _cond_ensure_init(cond);
    if (err) return err;

    int ret = ek_os_condvar_broadcast(cond->handle);
    return posix_err_from_ek(ret);
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
