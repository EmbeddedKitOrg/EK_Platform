/**
 * @file posix_rwlock.c
 * @brief POSIX 读写锁实现（零堆分配内嵌 ek_os_rwlock + PTHREAD_RWLOCK_INITIALIZER）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <string.h>
#    include <pthread.h>

int pthread_rwlockattr_init(pthread_rwlockattr_t *attr)
{
    if (!attr) return EINVAL;

    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->initialized = 1U;
    return 0;
}

int pthread_rwlockattr_destroy(pthread_rwlockattr_t *attr)
{
    if (!attr || !attr->initialized) return EINVAL;

    attr->initialized = 0U;
    return 0;
}

int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *attr, int pshared)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((pshared != PTHREAD_PROCESS_PRIVATE) && (pshared != PTHREAD_PROCESS_SHARED)) return EINVAL;

    attr->pshared = pshared;
    return 0;
}

int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *attr, int *pshared)
{
    if (!attr || !attr->initialized || !pshared) return EINVAL;

    *pshared = attr->pshared;
    return 0;
}

int pthread_rwlock_init(pthread_rwlock_t *rwlock, const pthread_rwlockattr_t *attr)
{
    if (!rwlock) return EINVAL;
    if (attr && !attr->initialized) return EINVAL;

    memset(rwlock, 0, sizeof(*rwlock));
    ek_os_rwlock_t *rw = ek_os_rwlock_create_static(rwlock->os.storage, sizeof(rwlock->os.storage));
    if (ek_is_err(rw)) return -ek_ptr_err(rw);

    rwlock->writer_tid = 0;
    rwlock->handle = rw;
    __atomic_store_n(&rwlock->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
    return 0;
}

static int _rwlock_ensure_init(pthread_rwlock_t *rwlock)
{
    if (!rwlock) return EINVAL;

    uint8_t st = __atomic_load_n(&rwlock->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_INIT) return 0;
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;

    bool locked = ek_os_kernel_sched_lock() > 0;
    st = __atomic_load_n(&rwlock->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        ek_os_rwlock_t *rw = ek_os_rwlock_create_static(rwlock->os.storage, sizeof(rwlock->os.storage));
        if (ek_is_err(rw))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return -ek_ptr_err(rw);
        }
        rwlock->writer_tid = 0;
        rwlock->handle = rw;
        __atomic_store_n(&rwlock->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
        st = EK_POSIX_OBJ_INIT;
    }
    if (locked) ek_os_kernel_sched_unlock();

    return (st == EK_POSIX_OBJ_INIT) ? 0 : EINVAL;
}

int pthread_rwlock_destroy(pthread_rwlock_t *rwlock)
{
    if (!rwlock) return EINVAL;

    uint8_t st = __atomic_load_n(&rwlock->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        __atomic_store_n(&rwlock->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
        return 0;
    }

    if (rwlock->writer_tid) return EBUSY;

    ek_os_rwlock_destroy(rwlock->handle);
    rwlock->handle = NULL;
    rwlock->writer_tid = 0;
    __atomic_store_n(&rwlock->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
    return 0;
}

int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    for (;;)
    {
        int ret = ek_os_rwlock_rlock(rwlock->handle, EK_OS_FOREVER);
        if (ret == -EINTR) continue;
        return posix_err_from_ek(ret);
    }
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t *rwlock)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int ret = ek_os_rwlock_tryrlock(rwlock->handle);
    if ((ret == -EAGAIN) || (ret == -EDEADLK)) return EBUSY;
    return posix_err_from_ek(ret);
}

int pthread_rwlock_timedrdlock(pthread_rwlock_t *rwlock, const struct timespec *abstime)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int ret = ek_os_rwlock_tryrlock(rwlock->handle);
    if (ret != -EAGAIN) return posix_err_from_ek(ret);

    int64_t ticks = 0;
    int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
    if (cerr < 0) return -cerr;

    for (;;)
    {
        ret = ek_os_rwlock_rlock(rwlock->handle, ticks);
        if (ret == -EINTR)
        {
            cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
            if (cerr < 0) return -cerr;
            continue;
        }
        if (ret == -EAGAIN) return ETIMEDOUT;
        return posix_err_from_ek(ret);
    }
}

int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if (cur_tid <= 0) return EPERM;

    for (;;)
    {
        int ret = ek_os_rwlock_wlock(rwlock->handle, EK_OS_FOREVER);
        if (ret == -EINTR) continue;
        if (!ret) rwlock->writer_tid = cur_tid;
        return posix_err_from_ek(ret);
    }
}

int pthread_rwlock_trywrlock(pthread_rwlock_t *rwlock)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if (cur_tid <= 0) return EPERM;

    int ret = ek_os_rwlock_trywlock(rwlock->handle);
    if (!ret)
    {
        rwlock->writer_tid = cur_tid;
        return 0;
    }
    if ((ret == -EAGAIN) || (ret == -EDEADLK)) return EBUSY;
    return -ret;
}

int pthread_rwlock_timedwrlock(pthread_rwlock_t *rwlock, const struct timespec *abstime)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if (cur_tid <= 0) return EPERM;

    int ret = ek_os_rwlock_trywlock(rwlock->handle);
    if (!ret)
    {
        rwlock->writer_tid = cur_tid;
        return 0;
    }
    if (ret != -EAGAIN) return -ret;

    int64_t ticks = 0;
    int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
    if (cerr < 0) return -cerr;

    for (;;)
    {
        ret = ek_os_rwlock_wlock(rwlock->handle, ticks);
        if (ret == -EINTR)
        {
            cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
            if (cerr < 0) return -cerr;
            continue;
        }
        if (!ret)
        {
            rwlock->writer_tid = cur_tid;
            return 0;
        }
        if (ret == -EAGAIN) return ETIMEDOUT;
        return -ret;
    }
}

int pthread_rwlock_unlock(pthread_rwlock_t *rwlock)
{
    int err = _rwlock_ensure_init(rwlock);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if (cur_tid <= 0) return EPERM;

    if (rwlock->writer_tid == cur_tid)
    {
        rwlock->writer_tid = 0;
        int ret = ek_os_rwlock_wunlock(rwlock->handle);
        return posix_err_from_ek(ret);
    }

    int ret = ek_os_rwlock_runlock(rwlock->handle);
    return posix_err_from_ek(ret);
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
