/**
 * @file pthread.h
 * @brief POSIX Threads 接口（基于 ek_platform RTOS 零堆分配同步原语）
 * @author N1netyNine99
 */

#ifndef _EK_POSIX_PTHREAD_H_
#define _EK_POSIX_PTHREAD_H_

#include "ek/conf_internal.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <stddef.h>
#    include <stdint.h>
#    include <sched.h>
#    include <time.h>
#    include <errno.h>

#    include "ek/os/thread.h"
#    include "ek/os/mutex.h"
#    include "ek/os/condvar.h"
#    include "ek/os/rwlock.h"
#    include "ek/os/barrier.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/* ========================================================================
 * 常量定义
 * ======================================================================== */

#    define PTHREAD_CREATE_JOINABLE 0
#    define PTHREAD_CREATE_DETACHED 1

#    define PTHREAD_EXPLICIT_SCHED  0
#    define PTHREAD_INHERIT_SCHED   1

#    define PTHREAD_SCOPE_SYSTEM    0
#    define PTHREAD_SCOPE_PROCESS   1

#    define PTHREAD_PROCESS_PRIVATE 0
#    define PTHREAD_PROCESS_SHARED  1

#    define PTHREAD_MUTEX_NORMAL     0
#    define PTHREAD_MUTEX_ERRORCHECK 1
#    define PTHREAD_MUTEX_RECURSIVE  2
#    define PTHREAD_MUTEX_DEFAULT    PTHREAD_MUTEX_NORMAL

#    define PTHREAD_PRIO_NONE    0
#    define PTHREAD_PRIO_INHERIT 1
#    define PTHREAD_PRIO_PROTECT 2

#    define PTHREAD_CANCEL_ENABLE       0
#    define PTHREAD_CANCEL_DISABLE      1
#    define PTHREAD_CANCEL_DEFERRED     0
#    define PTHREAD_CANCEL_ASYNCHRONOUS 1
#    define PTHREAD_CANCELED            ((void *)(intptr_t)-1)

#    define PTHREAD_BARRIER_SERIAL_THREAD (-1)
#    define PTHREAD_DESTRUCTOR_ITERATIONS 4
#    define PTHREAD_KEYS_MAX              EKCFG_POSIX_PTHREAD_KEYS_MAX
#    define PTHREAD_STACK_MIN             EKCFG_OS_THREAD_MIN_STACK

/* ========================================================================
 * 类型定义
 * ======================================================================== */

typedef int pthread_t;
typedef uint32_t pthread_key_t;

typedef struct
{
    volatile uint32_t state;
} pthread_once_t;

#    define PTHREAD_ONCE_INIT { 0U }

typedef struct
{
    void *stackaddr;
    size_t stacksize;
    struct sched_param schedparam;
    int schedpolicy;
    int detachstate;
    int inheritsched;
    int contentionscope;
    uint8_t initialized;
} pthread_attr_t;

typedef struct
{
    int type;
    int protocol;
    int pshared;
    uint8_t initialized;
} pthread_mutexattr_t;

typedef struct
{
    uint8_t state;
    uint8_t type;
    uint8_t protocol;
    uint8_t pshared;
    int owner_tid;
    uint32_t depth;
    ek_os_mutex_t *handle;
    union
    {
        void *align;
        uint8_t storage[EK_OS_MUTEX_STATIC_BUF_SIZE];
    } os;
} pthread_mutex_t;

#    define PTHREAD_MUTEX_INITIALIZER \
        { 0U, PTHREAD_MUTEX_DEFAULT, PTHREAD_PRIO_INHERIT, PTHREAD_PROCESS_PRIVATE, 0, 0U, NULL, { NULL } }
#    define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP \
        { 0U, PTHREAD_MUTEX_RECURSIVE, PTHREAD_PRIO_INHERIT, PTHREAD_PROCESS_PRIVATE, 0, 0U, NULL, { NULL } }
#    define PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP \
        { 0U, PTHREAD_MUTEX_ERRORCHECK, PTHREAD_PRIO_INHERIT, PTHREAD_PROCESS_PRIVATE, 0, 0U, NULL, { NULL } }

typedef struct
{
    clockid_t clock_id;
    int pshared;
    uint8_t initialized;
} pthread_condattr_t;

typedef struct
{
    uint8_t state;
    clockid_t clock_id;
    ek_os_condvar_t *handle;
    union
    {
        void *align;
        uint8_t storage[EK_OS_CONDVAR_STATIC_BUF_SIZE];
    } os;
} pthread_cond_t;

#    define PTHREAD_COND_INITIALIZER { 0U, CLOCK_REALTIME, NULL, { NULL } }

typedef struct
{
    int pshared;
    uint8_t initialized;
} pthread_rwlockattr_t;

typedef struct
{
    uint8_t state;
    int writer_tid;
    ek_os_rwlock_t *handle;
    union
    {
        void *align;
        uint8_t storage[EK_OS_RWLOCK_STATIC_BUF_SIZE];
    } os;
} pthread_rwlock_t;

#    define PTHREAD_RWLOCK_INITIALIZER { 0U, 0, NULL, { NULL } }

typedef struct
{
    int pshared;
    uint8_t initialized;
} pthread_barrierattr_t;

typedef struct
{
    uint8_t state;
    uint32_t expected;
    uint32_t arrived;
    ek_os_barrier_t *handle;
    union
    {
        void *align;
        uint8_t storage[EK_OS_BARRIER_STATIC_BUF_SIZE];
    } os;
} pthread_barrier_t;

/* ========================================================================
 * 线程属性接口
 * ======================================================================== */

int pthread_attr_init(pthread_attr_t *attr);
int pthread_attr_destroy(pthread_attr_t *attr);
int pthread_attr_setstacksize(pthread_attr_t *attr, size_t stacksize);
int pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *stacksize);
int pthread_attr_setstack(pthread_attr_t *attr, void *stackaddr, size_t stacksize);
int pthread_attr_getstack(const pthread_attr_t *attr, void **stackaddr, size_t *stacksize);
int pthread_attr_setstackaddr(pthread_attr_t *attr, void *stackaddr);
int pthread_attr_getstackaddr(const pthread_attr_t *attr, void **stackaddr);
int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate);
int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *detachstate);
int pthread_attr_setschedparam(pthread_attr_t *attr, const struct sched_param *param);
int pthread_attr_getschedparam(const pthread_attr_t *attr, struct sched_param *param);
int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy);
int pthread_attr_getschedpolicy(const pthread_attr_t *attr, int *policy);
int pthread_attr_setinheritsched(pthread_attr_t *attr, int inheritsched);
int pthread_attr_getinheritsched(const pthread_attr_t *attr, int *inheritsched);
int pthread_attr_setscope(pthread_attr_t *attr, int contentionscope);
int pthread_attr_getscope(const pthread_attr_t *attr, int *contentionscope);

/* ========================================================================
 * 线程生命周期、调度与常用扩展
 * ======================================================================== */

int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start_routine)(void *), void *arg);
void pthread_exit(void *retval) __attribute__((noreturn));
int pthread_join(pthread_t thread, void **retval);
int pthread_detach(pthread_t thread);
pthread_t pthread_self(void);
int pthread_equal(pthread_t t1, pthread_t t2);
int pthread_getschedparam(pthread_t thread, int *policy, struct sched_param *param);
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param *param);
int pthread_setschedprio(pthread_t thread, int prio);
int pthread_once(pthread_once_t *once_control, void (*init_routine)(void));

/* 常用非标准扩展 (_np) */
int pthread_setname_np(pthread_t thread, const char *name);
int pthread_getname_np(pthread_t thread, char *name, size_t len);
int pthread_tryjoin_np(pthread_t thread, void **retval);
int pthread_timedjoin_np(pthread_t thread, void **retval, const struct timespec *abstime);

/* ========================================================================
 * 互斥量接口
 * ======================================================================== */

int pthread_mutexattr_init(pthread_mutexattr_t *attr);
int pthread_mutexattr_destroy(pthread_mutexattr_t *attr);
int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type);
int pthread_mutexattr_gettype(const pthread_mutexattr_t *attr, int *type);
int pthread_mutexattr_setprotocol(pthread_mutexattr_t *attr, int protocol);
int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *attr, int *protocol);
int pthread_mutexattr_setpshared(pthread_mutexattr_t *attr, int pshared);
int pthread_mutexattr_getpshared(const pthread_mutexattr_t *attr, int *pshared);

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr);
int pthread_mutex_destroy(pthread_mutex_t *mutex);
int pthread_mutex_lock(pthread_mutex_t *mutex);
int pthread_mutex_trylock(pthread_mutex_t *mutex);
int pthread_mutex_timedlock(pthread_mutex_t *mutex, const struct timespec *abstime);
int pthread_mutex_unlock(pthread_mutex_t *mutex);

/* ========================================================================
 * 条件变量接口
 * ======================================================================== */

int pthread_condattr_init(pthread_condattr_t *attr);
int pthread_condattr_destroy(pthread_condattr_t *attr);
int pthread_condattr_setclock(pthread_condattr_t *attr, clockid_t clock_id);
int pthread_condattr_getclock(const pthread_condattr_t *attr, clockid_t *clock_id);
int pthread_condattr_setpshared(pthread_condattr_t *attr, int pshared);
int pthread_condattr_getpshared(const pthread_condattr_t *attr, int *pshared);

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr);
int pthread_cond_destroy(pthread_cond_t *cond);
int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex);
int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const struct timespec *abstime);
int pthread_cond_signal(pthread_cond_t *cond);
int pthread_cond_broadcast(pthread_cond_t *cond);

/* ========================================================================
 * 读写锁接口
 * ======================================================================== */

int pthread_rwlockattr_init(pthread_rwlockattr_t *attr);
int pthread_rwlockattr_destroy(pthread_rwlockattr_t *attr);
int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *attr, int pshared);
int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *attr, int *pshared);

int pthread_rwlock_init(pthread_rwlock_t *rwlock, const pthread_rwlockattr_t *attr);
int pthread_rwlock_destroy(pthread_rwlock_t *rwlock);
int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock);
int pthread_rwlock_tryrdlock(pthread_rwlock_t *rwlock);
int pthread_rwlock_timedrdlock(pthread_rwlock_t *rwlock, const struct timespec *abstime);
int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock);
int pthread_rwlock_trywrlock(pthread_rwlock_t *rwlock);
int pthread_rwlock_timedwrlock(pthread_rwlock_t *rwlock, const struct timespec *abstime);
int pthread_rwlock_unlock(pthread_rwlock_t *rwlock);

/* ========================================================================
 * 屏障接口
 * ======================================================================== */

int pthread_barrierattr_init(pthread_barrierattr_t *attr);
int pthread_barrierattr_destroy(pthread_barrierattr_t *attr);
int pthread_barrierattr_setpshared(pthread_barrierattr_t *attr, int pshared);
int pthread_barrierattr_getpshared(const pthread_barrierattr_t *attr, int *pshared);

int pthread_barrier_init(pthread_barrier_t *barrier, const pthread_barrierattr_t *attr, unsigned count);
int pthread_barrier_destroy(pthread_barrier_t *barrier);
int pthread_barrier_wait(pthread_barrier_t *barrier);

/* ========================================================================
 * 线程特有数据 (TSD Key) 接口
 * ======================================================================== */

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *));
int pthread_key_delete(pthread_key_t key);
void *pthread_getspecific(pthread_key_t key);
int pthread_setspecific(pthread_key_t key, const void *value);

#    ifdef __cplusplus
}
#    endif

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */

#endif /* _EK_POSIX_PTHREAD_H_ */
