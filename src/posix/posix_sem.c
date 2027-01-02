/**
 * @file posix_sem.c
 * @brief POSIX 无名信号量实现 (<semaphore.h>)
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_SEM == 1)

#    include <string.h>
#    include <semaphore.h>

int sem_init(sem_t *sem, int pshared, unsigned int value)
{
    __EK_UNUSED(pshared);

    if (!sem || (value > (unsigned int)SEM_VALUE_MAX))
    {
        errno = EINVAL;
        return -1;
    }

    memset(sem, 0, sizeof(*sem));
    ek_os_sem_t *s = ek_os_sem_create_static((size_t)value, sem->os.storage, sizeof(sem->os.storage));
    if (ek_is_err(s))
    {
        errno = -ek_ptr_err(s);
        return -1;
    }

    sem->handle = s;
    __atomic_store_n(&sem->state, EK_POSIX_OBJ_INIT, __ATOMIC_RELEASE);
    return 0;
}

int sem_destroy(sem_t *sem)
{
    if (!sem || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    ek_os_sem_destroy(sem->handle);
    sem->handle = NULL;
    __atomic_store_n(&sem->state, EK_POSIX_OBJ_DESTROYED, __ATOMIC_RELEASE);
    return 0;
}

int sem_wait(sem_t *sem)
{
    if (!sem || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    int ret = ek_os_sem_take(sem->handle, EK_OS_FOREVER);
    return posix_errno_ret(ret);
}

int sem_trywait(sem_t *sem)
{
    if (!sem || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    int ret = ek_os_sem_take(sem->handle, 0);
    return posix_errno_ret(ret);
}

int sem_timedwait(sem_t *sem, const struct timespec *abstime)
{
    if (!sem || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    /* POSIX 规定：若信号量可直接获取，不应因 abstime 无效而失败 */
    int ret = ek_os_sem_take(sem->handle, 0);
    if (!ret) return 0;
    if (ret != -EAGAIN) return posix_errno_ret(ret);

    int64_t ticks = 0;
    int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abstime, &ticks);
    if (cerr < 0)
    {
        errno = -cerr;
        return -1;
    }

    ret = ek_os_sem_take(sem->handle, ticks);
    if (ret == -EAGAIN)
    {
        errno = ETIMEDOUT;
        return -1;
    }
    return posix_errno_ret(ret);
}

int sem_post(sem_t *sem)
{
    if (!sem || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    int ret = ek_os_sem_give(sem->handle);
    return posix_errno_ret(ret);
}

int sem_getvalue(sem_t *sem, int *sval)
{
    if (!sem || !sval || (__atomic_load_n(&sem->state, __ATOMIC_ACQUIRE) != EK_POSIX_OBJ_INIT))
    {
        errno = EINVAL;
        return -1;
    }

    int cnt = ek_os_sem_count(sem->handle);
    if (cnt < 0)
    {
        errno = -cnt;
        return -1;
    }

    *sval = cnt;
    return 0;
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_SEM == 1) */
