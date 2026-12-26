/**
 * @file event.c
 * @brief RTOS 事件标志组实现
 * @author N1netyNine99
 */

#include "ek/os/event.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/arch.h"
#    include "ek/mem/heap.h"

struct ek_os_event
{
    ek_list_node_t wait_list; /**< 等待本事件标志组的线程链表，按线程优先级升序 */
    uint32_t bits; /**< 当前事件位图，bit 0..31 各自表示一个独立事件 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                 ((uintptr_t)0x45564e54UL)
#    define EVENT_HDR             (sizeof(void *))
#    define EVENT_FROM_BUF(buf)   ((ek_os_event_t *)(uintptr_t)((uintptr_t)(buf) + EVENT_HDR))
#    define EVENT_TO_BUF(e)       ((void *)(uintptr_t)((uintptr_t)(e) - EVENT_HDR))
#    define EVENT_GET_MAGIC(e)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(e) - EVENT_HDR))
#    define EVENT_SET_MAGIC(e, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(e) - EVENT_HDR) = (uintptr_t)(v))

static_assert(EVENT_HDR + sizeof(ek_os_event_t) <= EK_OS_EVENT_STATIC_BUF_SIZE,
              "EK_OS_EVENT_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_event_t) <= EK_OS_EVENT_STATIC_ALIGN,
              "ek_os_event_t alignment exceeds EK_OS_EVENT_STATIC_ALIGN");

static inline void _setup(ek_os_event_t *e)
{
    e->bits = 0;
    ek_list_init(&e->wait_list);
}

ek_os_event_t *ek_os_event_create(void)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);

    ek_os_event_t *e = ek_malloc(sizeof(*e));
    if (!e) return ek_err_ptr(-ENOMEM);

    e->mem_owned = true;
    _setup(e);

    return e;
}

ek_os_event_t *ek_os_event_create_static(void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_EVENT_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_EVENT_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_event_t *e = EVENT_FROM_BUF(buf);
    EVENT_SET_MAGIC(e, MAGIC);
    e->mem_owned = false;
    _setup(e);

    return e;
}

static inline bool _event_valid(const ek_os_event_t *e)
{
    if (ek_is_err_or_null(e)) return false;
    if (!e->mem_owned) return EVENT_GET_MAGIC(e) == MAGIC;
    return true;
}

void ek_os_event_destroy(ek_os_event_t *e)
{
    if (!_event_valid(e)) return;
    if (ek_arch_in_isr()) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = e->mem_owned;
    bool woke = os_waitq_wake_all_locked(&e->wait_list, -ECANCELED);
    if (woke) os_sched_reschedule_locked();
    if (!owned) EVENT_SET_MAGIC(e, 0);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(e);
}

#    define EVENT_FLAG_ANY   0U
#    define EVENT_FLAG_ALL   1U
#    define EVENT_FLAG_CLEAR 2U

typedef struct
{
    uint32_t want; /**< 期望等待的事件位掩码 */
    uint32_t got; /**< 唤醒时实际匹配到的事件位快照 */
    uint8_t flags; /**< 等待模式与清位标志（EVENT_FLAG_* 组合） */
} event_ctx_t;

static inline bool _match_event(const ek_os_event_t *e, const event_ctx_t *ctx)
{
    if (ctx->flags & EVENT_FLAG_ALL) return (e->bits & ctx->want) == ctx->want;
    return e->bits & ctx->want;
}

static int _event_wait(ek_os_event_t *e, uint32_t events, uint8_t mode, bool reset, int64_t timeout, uint32_t *got)
{
    if (!_event_valid(e)) return -ENOENT;
    if (ek_arch_in_isr()) return -EPERM;
    if (!events) return -EINVAL;

    event_ctx_t ctx = {
        .want = events,
        .flags = mode | (reset ? EVENT_FLAG_CLEAR : 0U),
    };

    uint32_t flags = ek_os_kernel_spin_lock();

    if (_match_event(e, &ctx))
    {
        if (got) *got = e->bits & events;
        if (reset) e->bits &= ~events;
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    if (!timeout)
    {
        ek_os_kernel_spin_unlock(flags);
        return -EAGAIN;
    }

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur))
    {
        ek_os_kernel_spin_unlock(flags);
        return -EPERM;
    }

    cur->wait.data = &ctx;

    // 若请求唤醒清位（EVENT_FLAG_CLEAR），由发送端唤醒时统一完成清位
    int err = os_waitq_wait_locked(&e->wait_list, timeout, flags);

    flags = ek_os_kernel_spin_lock();
    cur->wait.data = NULL;
    ek_os_kernel_spin_unlock(flags);

    if (!err && got) *got = ctx.got;

    return err;
}

int ek_os_event_wait(ek_os_event_t *e, uint32_t events, bool reset, int64_t timeout, uint32_t *got)
{
    return _event_wait(e, events, EVENT_FLAG_ANY, reset, timeout, got);
}

int ek_os_event_wait_all(ek_os_event_t *e, uint32_t events, bool reset, int64_t timeout, uint32_t *got)
{
    return _event_wait(e, events, EVENT_FLAG_ALL, reset, timeout, got);
}

static int _event_update(ek_os_event_t *e, uint32_t events, uint32_t mask)
{
    if (!_event_valid(e)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    // 仅更新 mask 指定位，保留其余位不变
    e->bits = (e->bits & ~mask) | (events & mask);

    if (!e->bits || ek_list_is_empty(&e->wait_list))
    {
        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    os_timeout_defer_begin_locked();

    // 先快照并唤醒所有满足匹配条件的等待线程，最后统一清除请求清位的标志（支持广播同时唤醒）
    ek_list_node_t *p = NULL;
    ek_list_node_t *n = NULL;
    uint32_t clear_mask = 0;
    bool woke = false;
    ek_list_foreach_safe(p, n, &e->wait_list)
    {
        os_thread_t *thrd = EK_CONTAINER_OF(p, os_thread_t, wait.node);
        event_ctx_t *ctx = (event_ctx_t *)thrd->wait.data;

        if (!_match_event(e, ctx)) continue;

        ctx->got = e->bits & ctx->want;
        if (ctx->flags & EVENT_FLAG_CLEAR) clear_mask |= ctx->want;

        os_waitq_wake_thread_locked(thrd, 0);
        woke = true;
    }

    if (clear_mask) e->bits &= ~clear_mask;
    if (woke) os_sched_reschedule_locked();
    os_timeout_defer_end_locked();

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_event_post(ek_os_event_t *e, uint32_t events)
{
    return _event_update(e, events, events);
}

int ek_os_event_set(ek_os_event_t *e, uint32_t events)
{
    return _event_update(e, events, UINT32_MAX);
}

int ek_os_event_set_masked(ek_os_event_t *e, uint32_t events, uint32_t mask)
{
    return _event_update(e, events, mask);
}

int ek_os_event_clear(ek_os_event_t *e, uint32_t events)
{
    if (!_event_valid(e)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();

    e->bits &= ~events;

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

#endif /* EKCFG_OS == 1 */
