/**
 * @file semaphore.h
 * @brief POSIX 无名信号量接口（基于 ek_platform RTOS 零堆分配信号量）
 * @author N1netyNine99
 */

#ifndef _EK_POSIX_SEMAPHORE_H_
#define _EK_POSIX_SEMAPHORE_H_

#include "ek/conf_internal.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_SEM == 1)

#    include <limits.h>
#    include <stdint.h>
#    include <time.h>
#    include "ek/os/sem.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

#    define SEM_VALUE_MAX INT_MAX
#    define SEM_FAILED    ((sem_t *)0)

typedef struct
{
    uint8_t state;
    ek_os_sem_t *handle;
    union
    {
        void *align;
        uint8_t storage[EK_OS_SEM_STATIC_BUF_SIZE];
    } os;
} sem_t;

int sem_init(sem_t *sem, int pshared, unsigned int value);
int sem_destroy(sem_t *sem);
int sem_wait(sem_t *sem);
int sem_trywait(sem_t *sem);
int sem_timedwait(sem_t *sem, const struct timespec *abstime);
int sem_post(sem_t *sem);
int sem_getvalue(sem_t *sem, int *sval);

#    ifdef __cplusplus
}
#    endif

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_SEM == 1) */

#endif /* _EK_POSIX_SEMAPHORE_H_ */
