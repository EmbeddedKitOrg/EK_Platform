/**
 * @file barrier.c
 * @brief RTOS 屏障实现
 * @author N1netyNine99
 */

#include "ek/os/barrier.h"

#if EKCFG_OS == 1
#    include "os_priv.h"
#    include "ek/os/kernel.h"
#    include "ek/mem/heap.h"
#    include "ek/core/arch.h"

struct ek_os_barrier
{
    ek_list_node_t wait_list; /**< 等待本屏障的线程链表，按线程有效优先级升序 */
    uint32_t count; /**< 本轮已到达并等待在屏障处的线程计数 */
    uint32_t expected; /**< 本轮触发放行所需的线程总数量（必须大于 0） */
    uint32_t generation; /**< 轮次代号，每次放行或 reset 递增，用于防跨轮次误回滚计数 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                      ((uintptr_t)0x42415252UL)
#    define BARRIER_HDR                (sizeof(void *))
#    define BARRIER_FROM_BUF(buf)      ((ek_os_barrier_t *)(uintptr_t)((uintptr_t)(buf) + BARRIER_HDR))
#    define BARRIER_TO_BUF(barrier)    ((void *)(uintptr_t)((uintptr_t)(barrier) - BARRIER_HDR))
#    define BARRIER_GET_MAGIC(barrier) (*(const uintptr_t *)(uintptr_t)((uintptr_t)(barrier) - BARRIER_HDR))
#    define BARRIER_SET_MAGIC(barrier, v) \
        (*(uintptr_t *)(uintptr_t)((uintptr_t)(barrier) - BARRIER_HDR) = (uintptr_t)(v))

static_assert(BARRIER_HDR + sizeof(ek_os_barrier_t) <= EK_OS_BARRIER_STATIC_BUF_SIZE,
              "EK_OS_BARRIER_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_barrier_t) <= EK_OS_BARRIER_STATIC_ALIGN,
              "ek_os_barrier_t alignment exceeds EK_OS_BARRIER_STATIC_ALIGN");

ek_os_barrier_t *ek_os_barrier_create(uint32_t expected)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!expected) return ek_err_ptr(-EINVAL);

    ek_os_barrier_t *barrier = ek_malloc(sizeof(*barrier));
    if (!barrier) return ek_err_ptr(-ENOMEM);

    barrier->mem_owned = true;
    barrier->count = 0;
    barrier->generation = 0;
    barrier->expected = expected;
    ek_list_init(&barrier->wait_list);

    return barrier;
}

ek_os_barrier_t *ek_os_barrier_create_static(void *buf, size_t size, uint32_t expected)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_BARRIER_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_BARRIER_STATIC_ALIGN) return ek_err_ptr(-EINVAL);
    if (!expected) return ek_err_ptr(-EINVAL);

    ek_os_barrier_t *barrier = BARRIER_FROM_BUF(buf);
    barrier->mem_owned = false;
    barrier->count = 0;
    barrier->generation = 0;
    barrier->expected = expected;
    ek_list_init(&barrier->wait_list);

    BARRIER_SET_MAGIC(barrier, MAGIC);

    return barrier;
}

static inline bool _barrier_valid(const ek_os_barrier_t *barrier)
{
    if (ek_is_err_or_null(barrier)) return false;
    if (barrier->mem_owned) return true;
    return BARRIER_GET_MAGIC(barrier) == MAGIC;
}

void ek_os_barrier_destroy(ek_os_barrier_t *barrier)
{
    if (ek_arch_in_isr()) return;
    if (!_barrier_valid(barrier)) return;

    uint32_t flags = ek_os_kernel_spin_lock();

    bool owned = barrier->mem_owned;

    bool woke = os_waitq_wake_all_locked(&barrier->wait_list, -ECANCELED);
    if (woke) os_sched_reschedule_locked();

    if (!owned) BARRIER_SET_MAGIC(barrier, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(barrier);
}

int ek_os_barrier_reset(ek_os_barrier_t *barrier, uint32_t expected)
{
    if (!_barrier_valid(barrier)) return -ENOENT;
    if (!expected) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    if (!ek_list_is_empty(&barrier->wait_list) || barrier->count)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EBUSY;
    }

    barrier->expected = expected;
    barrier->generation++;

    ek_os_kernel_spin_unlock(flags);

    return 0;
}

int ek_os_barrier_wait(ek_os_barrier_t *barrier, int64_t timeout)
{
    if (!_barrier_valid(barrier)) return -ENOENT;
    if (ek_arch_in_isr()) return -EPERM;

    uint32_t flags = ek_os_kernel_spin_lock();

    const os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    if (!barrier->expected || barrier->count >= barrier->expected)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EINVAL;
    }

    if (barrier->count + 1U == barrier->expected)
    {
        barrier->count = 0U;
        barrier->generation++;
        bool woke = os_waitq_wake_all_locked(&barrier->wait_list, 0);
        if (woke) os_sched_reschedule_locked();

        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    barrier->count++;
    uint32_t gen = barrier->generation;
    int err = os_waitq_wait_locked(&barrier->wait_list, timeout, flags);
    if (!err || err == -ECANCELED) return err;

    // 仅在同一代且对象仍有效时退还等待计数，避免跨轮次误扣
    flags = ek_os_kernel_spin_lock();
    if (_barrier_valid(barrier) && barrier->generation == gen && barrier->count)
    {
        barrier->count--;
    }
    ek_os_kernel_spin_unlock(flags);

    return err;
}

#endif /* EKCFG_OS == 1 */
