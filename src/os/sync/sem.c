/**
 * @file sem.c
 * @brief RTOS 计数信号量实现
 * @author N1netyNine99
 */

#include "ek/os/sem.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/os/kernel.h"
#    include "ek/mem/heap.h"
#    include "ek/core/arch.h"

struct ek_os_sem
{
    ek_list_node_t wait_list; /**< 等待本信号量的线程链表，按线程优先级升序 */
    size_t count; /**< 当前可用计数 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                 ((uintptr_t)0x53454D50UL)
#    define SEM_HDR               (sizeof(void *))
#    define SEM_FROM_BUF(buf)     ((ek_os_sem_t *)(uintptr_t)((uintptr_t)(buf) + SEM_HDR))
#    define SEM_TO_BUF(sem)       ((void *)(uintptr_t)((uintptr_t)(sem) - SEM_HDR))
#    define SEM_GET_MAGIC(sem)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(sem) - SEM_HDR))
#    define SEM_SET_MAGIC(sem, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(sem) - SEM_HDR) = (uintptr_t)(v))

static_assert(SEM_HDR + sizeof(ek_os_sem_t) <= EK_OS_SEM_STATIC_BUF_SIZE, "EK_OS_SEM_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_sem_t) <= EK_OS_SEM_STATIC_ALIGN, "ek_os_sem_t alignment exceeds EK_OS_SEM_STATIC_ALIGN");

ek_os_sem_t *ek_os_sem_create(size_t init)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);

    ek_os_sem_t *sem = ek_malloc(sizeof(*sem));
    if (!sem) return ek_err_ptr(-ENOMEM);

    sem->mem_owned = true;
    sem->count = init;
    ek_list_init(&sem->wait_list);

    return sem;
}

ek_os_sem_t *ek_os_sem_create_static(size_t init, void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_SEM_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_SEM_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_sem_t *sem = SEM_FROM_BUF(buf);
    SEM_SET_MAGIC(sem, MAGIC);

    sem->mem_owned = false;
    sem->count = init;
    ek_list_init(&sem->wait_list);
    return sem;
}

static inline bool _sem_valid(const ek_os_sem_t *sem)
{
    if (ek_is_err_or_null(sem)) return false;
    if (sem->mem_owned) return true;
    return SEM_GET_MAGIC(sem) == MAGIC;
}

void ek_os_sem_destroy(ek_os_sem_t *sem)
{
    if (!_sem_valid(sem)) return;
    if (ek_arch_in_isr()) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = sem->mem_owned;

    bool woke = os_waitq_wake_all_locked(&sem->wait_list, -ECANCELED);
    if (woke) os_sched_reschedule_locked();
    if (!owned) SEM_SET_MAGIC(sem, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(sem);
}

int ek_os_sem_give(ek_os_sem_t *sem)
{
    if (!_sem_valid(sem)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    bool woke = false;
    if (ek_list_is_empty(&sem->wait_list) && sem->count < SIZE_MAX)
    {
        sem->count++;
    }
    else woke = os_waitq_wake_one_locked(&sem->wait_list, 0);

    if (woke) os_sched_reschedule_locked();

    ek_os_kernel_spin_unlock(flags);

    return 0;
}

int ek_os_sem_take(ek_os_sem_t *sem, int64_t timeout)
{
    if (!_sem_valid(sem)) return -ENOENT;
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();

    if (sem->count)
    {
        sem->count--;
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    return os_waitq_wait_locked(&sem->wait_list, timeout, flags);
}

int ek_os_sem_count(ek_os_sem_t *sem)
{
    if (!_sem_valid(sem)) return -ENOENT;
    return sem->count;
}

#endif /* EKCFG_OS == 1 */
