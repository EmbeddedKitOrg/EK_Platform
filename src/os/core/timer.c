/**
 * @file timer.c
 * @brief RTOS 软件定时器实现
 * @author N1netyNine99
 */

#include "ek/os/timer.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/arch.h"
#    include "ek/mem/heap.h"

struct ek_os_timer
{
    os_timeout_t timeout; /**< 挂在全局 Tickless 超时链表上的侵入式节点 */
    int64_t period; /**< 周期重载步长（内核时间基计数）；0 表示单次触发 */
    ek_os_timer_fn_t fn; /**< 用户到期回调函数 */
    void *arg; /**< 传给回调函数的用户参数 */
    bool mem_owned; /**< true 表示控制块由内核堆分配；false 表示位于调用者静态缓冲区 */
};

#    define MAGIC                   ((uintptr_t)0x54494D52UL)
#    define TIMER_HDR               ((size_t)EK_OS_TIMER_STATIC_ALIGN)
#    define TIMER_FROM_BUF(buf)     ((ek_os_timer_t *)(uintptr_t)((uintptr_t)(buf) + TIMER_HDR))
#    define TIMER_TO_BUF(timer)     ((void *)(uintptr_t)((uintptr_t)(timer) - TIMER_HDR))
#    define TIMER_GET_MAGIC(timer)  (*(const uintptr_t *)(uintptr_t)((uintptr_t)(timer) - TIMER_HDR))
#    define TIMER_SET_MAGIC(tmr, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(tmr) - TIMER_HDR) = (uintptr_t)(v))

static_assert(TIMER_HDR + sizeof(ek_os_timer_t) <= EK_OS_TIMER_STATIC_BUF_SIZE,
              "EK_OS_TIMER_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_timer_t) <= EK_OS_TIMER_STATIC_ALIGN,
              "ek_os_timer_t alignment exceeds EK_OS_TIMER_STATIC_ALIGN");

static inline void _timer_setup(ek_os_timer_t *timer, ek_os_timer_fn_t fn, void *arg, bool mem_owned)
{
    os_timeout_node_init(&timer->timeout);
    timer->period = 0LL;
    timer->fn = fn;
    timer->arg = arg;
    timer->mem_owned = mem_owned;
}

ek_os_timer_t *ek_os_timer_create(ek_os_timer_fn_t fn, void *arg)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!fn) return ek_err_ptr(-EINVAL);

    ek_os_timer_t *timer = ek_malloc(sizeof(*timer));
    if (!timer) return ek_err_ptr(-ENOMEM);

    _timer_setup(timer, fn, arg, true);
    return timer;
}

ek_os_timer_t *ek_os_timer_create_static(void *buf, size_t size, ek_os_timer_fn_t fn, void *arg)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || !fn || size < EK_OS_TIMER_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_TIMER_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_timer_t *timer = TIMER_FROM_BUF(buf);
    TIMER_SET_MAGIC(timer, MAGIC);
    _timer_setup(timer, fn, arg, false);

    return timer;
}

static inline bool _timer_valid(const ek_os_timer_t *timer)
{
    if (ek_is_err_or_null(timer)) return false;
    if (timer->mem_owned) return true;
    return TIMER_GET_MAGIC(timer) == MAGIC;
}

void ek_os_timer_destroy(ek_os_timer_t *timer)
{
    if (ek_arch_in_isr()) return;
    if (!_timer_valid(timer)) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = timer->mem_owned;

    os_timeout_abort_locked(&timer->timeout);
    if (!owned) TIMER_SET_MAGIC(timer, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(timer);
}

static void _timer_timeout(os_timeout_t *t, uint64_t now)
{
    __EK_UNUSED(now);

    ek_os_timer_t *timer = EK_CONTAINER_OF(t, ek_os_timer_t, timeout);
    ek_os_timer_fn_t fn = timer->fn;
    void *arg = timer->arg;

    if (timer->period) os_timeout_add_locked(t, timer->period, _timer_timeout);

    if (fn) fn(timer, arg);
}

int ek_os_timer_start(ek_os_timer_t *timer, int64_t duration, int64_t period)
{
    if (!_timer_valid(timer)) return -ENOENT;
    if (duration < 0 || period < 0) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    timer->period = period;
    os_timeout_add_locked(&timer->timeout, duration, _timer_timeout);

    ek_os_kernel_spin_unlock(flags);

    return 0;
}

int ek_os_timer_stop(ek_os_timer_t *timer)
{
    if (!_timer_valid(timer)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    timer->period = 0LL;
    os_timeout_abort_locked(&timer->timeout);

    ek_os_kernel_spin_unlock(flags);

    return 0;
}

bool ek_os_timer_is_running(const ek_os_timer_t *timer)
{
    if (!_timer_valid(timer)) return false;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool running = os_timeout_is_active_locked(&timer->timeout);
    ek_os_kernel_spin_unlock(flags);

    return running;
}

uint64_t ek_os_timer_remaining(const ek_os_timer_t *timer)
{
    if (!_timer_valid(timer)) return 0ULL;

    uint32_t flags = ek_os_kernel_spin_lock();
    uint64_t remaining = os_timeout_remaining_locked(&timer->timeout);
    ek_os_kernel_spin_unlock(flags);

    return remaining;
}

#endif /* EKCFG_OS == 1 */
