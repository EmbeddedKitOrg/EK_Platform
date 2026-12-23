/**
 * @file timeout.c
 * @brief RTOS 无滴答（Tickless）通用超时队列与硬件闹钟仲裁实现
 * @author N1netyNine99
 */

#include "ek/os/kernel.h"

#if EKCFG_OS == 1

#    include "os_priv.h"

static ek_os_timer_ops_t s_timer_ops;
static ek_list_node_t s_timeout_list = EK_LIST_HEAD_INIT(s_timeout_list);
static uint8_t s_defer_depth;
static bool s_sync_dirty;

static void _hw_timer_sync_locked(void)
{
    if (!s_timer_ops.now || !s_timer_ops.set_timeout) return;

    if (ek_list_is_empty(&s_timeout_list))
    {
        s_timer_ops.set_timeout(EK_OS_FOREVER);
        return;
    }

    const os_timeout_t *head = EK_CONTAINER_OF(ek_list_get_first(&s_timeout_list), os_timeout_t, node);
    uint64_t now = s_timer_ops.now();
    uint64_t delta = (head->deadline > now) ? (head->deadline - now) : 0ULL;

    s_timer_ops.set_timeout((delta > (uint64_t)INT64_MAX) ? INT64_MAX : (int64_t)delta);
}

static inline void _hw_sync_request_locked(void)
{
    if (s_defer_depth)
    {
        s_sync_dirty = true;
    }
    else
    {
        _hw_timer_sync_locked();
    }
}

void os_timeout_init(const ek_os_timer_ops_t *ops)
{
    if (ops) s_timer_ops = *ops;
    s_defer_depth = 0U;
    s_sync_dirty = false;
}

uint64_t os_timeout_now(void)
{
    return s_timer_ops.now ? s_timer_ops.now() : 0ULL;
}

void os_timeout_add_locked(os_timeout_t *t, int64_t rel_ticks, os_timeout_cb_t cb)
{
    if (!t || rel_ticks < 0 || !s_timer_ops.now || !s_timer_ops.set_timeout) return;

    bool was_head = false;
    if (t->deadline != OS_TIMEOUT_NONE)
    {
        was_head = !ek_list_is_empty(&s_timeout_list) && (ek_list_get_first(&s_timeout_list) == &t->node);
        ek_list_remove(&t->node);
        t->deadline = OS_TIMEOUT_NONE;
    }

    uint64_t now = s_timer_ops.now();
    uint64_t rel = (uint64_t)rel_ticks;
    // 保留 UINT64_MAX 专用于 OS_TIMEOUT_NONE 哨兵
    uint64_t ddl = (rel >= (OS_TIMEOUT_NONE - 1ULL - now)) ? (OS_TIMEOUT_NONE - 1ULL) : (now + rel);

    t->deadline = ddl;
    t->cb = cb;

    ek_list_node_t *pnode = NULL;
    ek_list_foreach(pnode, &s_timeout_list)
    {
        const os_timeout_t *cur = EK_CONTAINER_OF(pnode, os_timeout_t, node);
        if (ddl < cur->deadline) break;
    }
    ek_list_insert_before(pnode, &t->node);

    if (was_head || ek_list_get_first(&s_timeout_list) == &t->node)
    {
        _hw_sync_request_locked();
    }
}

bool os_timeout_abort_locked(os_timeout_t *t)
{
    if (!t || t->deadline == OS_TIMEOUT_NONE) return false;

    bool was_head = !ek_list_is_empty(&s_timeout_list) && (ek_list_get_first(&s_timeout_list) == &t->node);
    ek_list_remove(&t->node);
    t->deadline = OS_TIMEOUT_NONE;
    t->cb = NULL;

    if (was_head) _hw_sync_request_locked();
    return true;
}

uint64_t os_timeout_remaining_locked(const os_timeout_t *t)
{
    if (!t || t->deadline == OS_TIMEOUT_NONE || !s_timer_ops.now) return 0ULL;

    uint64_t now = s_timer_ops.now();
    return (t->deadline > now) ? (t->deadline - now) : 0ULL;
}

void os_timeout_defer_begin_locked(void)
{
    if (s_defer_depth < UINT8_MAX) s_defer_depth++;
}

void os_timeout_defer_end_locked(void)
{
    if (!s_defer_depth) return;

    if (--s_defer_depth == 0U && s_sync_dirty)
    {
        s_sync_dirty = false;
        _hw_timer_sync_locked();
    }
}

void os_timeout_announce_isr(void)
{
    if (!s_timer_ops.now || !s_timer_ops.set_timeout) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    os_timeout_defer_begin_locked();

    uint64_t now = s_timer_ops.now();
    // 每次重新读取队头：回调内可能摘除或插入其他超时节点
    while (!ek_list_is_empty(&s_timeout_list))
    {
        os_timeout_t *t = EK_CONTAINER_OF(ek_list_get_first(&s_timeout_list), os_timeout_t, node);
        if (t->deadline > now) break;

        os_timeout_cb_t cb = t->cb;
        ek_list_remove(&t->node);
        t->deadline = OS_TIMEOUT_NONE;
        t->cb = NULL;

        if (cb) cb(t, now);
    }

    // 无论是否触发回调，退出中断前统一按最新队头重编一次硬件闹钟
    s_sync_dirty = true;
    os_timeout_defer_end_locked();
    ek_os_kernel_spin_unlock(flags);
}

#endif /* EKCFG_OS == 1 */
