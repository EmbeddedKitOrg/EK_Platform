/**
 * @file posix_mutex.c
 * @brief POSIX 互斥量实现（零堆分配内嵌 ek_os_mutex + PTHREAD_MUTEX_INITIALIZER 懒初始化）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <limits.h>
#    include <string.h>
#    include <pthread.h>

int pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
    if (!attr) return EINVAL;

    attr->type = PTHREAD_MUTEX_DEFAULT;
    attr->protocol = PTHREAD_PRIO_INHERIT;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->initialized = 1U;
    return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attr)
{
    if (!attr || !attr->initialized) return EINVAL;

    attr->initialized = 0U;
    return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((type != PTHREAD_MUTEX_NORMAL) && (type != PTHREAD_MUTEX_ERRORCHECK) && (type != PTHREAD_MUTEX_RECURSIVE))
    {
        return EINVAL;
    }

    attr->type = type;
    return 0;
}

int pthread_mutexattr_gettype(const pthread_mutexattr_t *attr, int *type)
{
    if (!attr || !attr->initialized || !type) return EINVAL;

    *type = attr->type;
    return 0;
}

int pthread_mutexattr_setprotocol(pthread_mutexattr_t *attr, int protocol)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((protocol == PTHREAD_PRIO_NONE) || (protocol == PTHREAD_PRIO_INHERIT))
    {
        attr->protocol = protocol;
        return 0;
    }
    if (protocol == PTHREAD_PRIO_PROTECT) return ENOTSUP;
    return EINVAL;
}

int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *attr, int *protocol)
{
    if (!attr || !attr->initialized || !protocol) return EINVAL;

    *protocol = attr->protocol;
    return 0;
}

int pthread_mutexattr_setpshared(pthread_mutexattr_t *attr, int pshared)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((pshared != PTHREAD_PROCESS_PRIVATE) && (pshared != PTHREAD_PROCESS_SHARED)) return EINVAL;

    attr->pshared = pshared;
    return 0;
}

int pthread_mutexattr_getpshared(const pthread_mutexattr_t *attr, int *pshared)
{
    if (!attr || !attr->initialized || !pshared) return EINVAL;

    *pshared = attr->pshared;
    return 0;
}

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
    if (!mutex) return EINVAL;

    uint8_t type = PTHREAD_MUTEX_DEFAULT;
    uint8_t protocol = PTHREAD_PRIO_INHERIT;
    uint8_t pshared = PTHREAD_PROCESS_PRIVATE;

    if (attr)
    {
        if (!attr->initialized) return EINVAL;
        type = (uint8_t)attr->type;
        protocol = (uint8_t)attr->protocol;
        pshared = (uint8_t)attr->pshared;
    }

    memset(mutex, 0, sizeof(*mutex));
    ek_os_mutex_t *m = ek_os_mutex_create_static(mutex->os.storage, sizeof(mutex->os.storage));
    if (ek_is_err(m)) return -ek_ptr_err(m);

    mutex->type = type;
    mutex->protocol = protocol;
    mutex->pshared = pshared;
    mutex->owner_tid = 0;
    mutex->depth = 0U;
    mutex->handle = m;
    __atomic_store_n(&mutex->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
    return 0;
}

int posix_mutex_ensure_init(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;

    uint8_t st = __atomic_load_n(&mutex->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_INIT) return 0;
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;

    bool locked = ek_os_kernel_sched_lock() > 0;
    st = __atomic_load_n(&mutex->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        ek_os_mutex_t *m = ek_os_mutex_create_static(mutex->os.storage, sizeof(mutex->os.storage));
        if (ek_is_err(m))
        {
            if (locked) ek_os_kernel_sched_unlock();
            return -ek_ptr_err(m);
        }
        mutex->owner_tid = 0;
        mutex->depth = 0U;
        mutex->handle = m;
        __atomic_store_n(&mutex->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
        st = EK_POSIX_OBJ_INIT;
    }
    if (locked) ek_os_kernel_sched_unlock();

    return (st == EK_POSIX_OBJ_INIT) ? 0 : EINVAL;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;

    uint8_t st = __atomic_load_n(&mutex->state, __ATOMIC_ACQUIRE);
    if (st == EK_POSIX_OBJ_DESTROYED) return EINVAL;
    if (st == EK_POSIX_OBJ_UNINIT)
    {
        __atomic_store_n(&mutex->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
        return 0;
    }

    if (mutex->owner_tid) return EBUSY;

    ek_os_mutex_destroy(mutex->handle);
    mutex->handle = NULL;
    mutex->owner_tid = 0;
    mutex->depth = 0U;
    __atomic_store_n(&mutex->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
    return 0;
}

static int _mutex_lock_common(pthread_mutex_t *mutex, int64_t timeout, bool is_try)
{
    int err = posix_mutex_ensure_init(mutex);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if (cur_tid <= 0) return EPERM;

    if (mutex->owner_tid == cur_tid)
    {
        if (mutex->type == PTHREAD_MUTEX_RECURSIVE)
        {
            if (mutex->depth == UINT32_MAX) return EAGAIN;
            int ret = ek_os_mutex_lock(mutex->handle, 0);
            if (ret < 0) return (ret == -EOVERFLOW) ? EAGAIN : -ret;
            mutex->depth++;
            return 0;
        }
        return is_try ? EBUSY : EDEADLK;
    }

    int ret = ek_os_mutex_lock(mutex->handle, timeout);
    if (ret < 0)
    {
        if (ret == -EAGAIN) return is_try ? EBUSY : ETIMEDOUT;
        return -ret;
    }

    mutex->owner_tid = cur_tid;
    mutex->depth = 1U;
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)
{
    for (;;)
    {
        int err = _mutex_lock_common(mutex, EK_OS_FOREVER, false);
        if (err == EINTR) continue;
        return err;
    }
}

int pthread_mutex_trylock(pthread_mutex_t *mutex)
{
    return _mutex_lock_common(mutex, 0, true);
}

int pthread_mutex_timedlock(pthread_mutex_t *mutex, const struct timespec *abstime)
{
    /* POSIX 允许先尝试立即获取；仅当需要阻塞时才强校验 abstime */
    int try_err = _mutex_lock_common(mutex, 0, true);
    if (try_err != EBUSY) return try_err;

    int64_t ticks = 0;
    int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
    if (cerr < 0) return -cerr;

    for (;;)
    {
        int err = _mutex_lock_common(mutex, ticks, false);
        if (err == EINTR)
        {
            cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
            if (cerr < 0) return -cerr;
            continue;
        }
        return err;
    }
}

int pthread_mutex_unlock(pthread_mutex_t *mutex)
{
    int err = posix_mutex_ensure_init(mutex);
    if (err) return err;

    int cur_tid = ek_os_kernel_current_tid();
    if ((cur_tid <= 0) || (mutex->owner_tid != cur_tid) || !mutex->depth)
    {
        return EPERM;
    }

    if (mutex->depth > 1U)
    {
        mutex->depth--;
        int ret = ek_os_mutex_unlock(mutex->handle);
        return posix_err_from_ek(ret);
    }

    mutex->depth = 0U;
    mutex->owner_tid = 0;
    int ret = ek_os_mutex_unlock(mutex->handle);
    return posix_err_from_ek(ret);
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
