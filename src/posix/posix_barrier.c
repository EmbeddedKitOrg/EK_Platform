/**
 * @file posix_barrier.c
 * @brief POSIX 屏障实现（零堆分配内嵌 ek_os_barrier + SERIAL_THREAD 选举）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <string.h>
#    include <pthread.h>

int pthread_barrierattr_init(pthread_barrierattr_t *attr)
{
    if (!attr) return EINVAL;

    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->initialized = 1U;
    return 0;
}

int pthread_barrierattr_destroy(pthread_barrierattr_t *attr)
{
    if (!attr || !attr->initialized) return EINVAL;

    attr->initialized = 0U;
    return 0;
}

int pthread_barrierattr_setpshared(pthread_barrierattr_t *attr, int pshared)
{
    if (!attr || !attr->initialized) return EINVAL;
    if ((pshared != PTHREAD_PROCESS_PRIVATE) && (pshared != PTHREAD_PROCESS_SHARED)) return EINVAL;

    attr->pshared = pshared;
    return 0;
}

int pthread_barrierattr_getpshared(const pthread_barrierattr_t *attr, int *pshared)
{
    if (!attr || !attr->initialized || !pshared) return EINVAL;

    *pshared = attr->pshared;
    return 0;
}

int pthread_barrier_init(pthread_barrier_t *barrier, const pthread_barrierattr_t *attr, unsigned count)
{
    if (!barrier || !count) return EINVAL;
    if (attr && !attr->initialized) return EINVAL;

    memset(barrier, 0, sizeof(*barrier));
    ek_os_barrier_t *b = ek_os_barrier_create_static(barrier->os.storage, sizeof(barrier->os.storage), (uint32_t)count);
    if (ek_is_err(b)) return -ek_ptr_err(b);

    barrier->expected = (uint32_t)count;
    barrier->arrived = 0U;
    barrier->handle = b;
    __atomic_store_n(&barrier->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
    return 0;
}

int pthread_barrier_destroy(pthread_barrier_t *barrier)
{
    if (!barrier) return EINVAL;

    uint8_t st = __atomic_load_n(&barrier->state, __ATOMIC_ACQUIRE);
    if (st != EK_POSIX_OBJ_INIT) return EINVAL;

    ek_os_barrier_destroy(barrier->handle);
    barrier->handle = NULL;
    barrier->expected = 0U;
    barrier->arrived = 0U;
    __atomic_store_n(&barrier->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
    return 0;
}

int pthread_barrier_wait(pthread_barrier_t *barrier)
{
    if (!barrier || (__atomic_load_n(&barrier->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        return EINVAL;
    }

    uint32_t flags = ek_os_kernel_spin_lock();
    bool is_serial = (++barrier->arrived == barrier->expected);
    if (is_serial) barrier->arrived = 0U;
    ek_os_kernel_spin_unlock(flags);

    for (;;)
    {
        int ret = ek_os_barrier_wait(barrier->handle, EK_OS_FOREVER);
        if (ret == -EINTR) continue;
        if (ret < 0) return -ret;
        return is_serial ? PTHREAD_BARRIER_SERIAL_THREAD : 0;
    }
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
