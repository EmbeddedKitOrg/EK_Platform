/**
 * @file msgq.c
 * @brief RTOS 定长消息队列实现
 * @author N1netyNine99
 */

#include "ek/os/msgq.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/os/kernel.h"
#    include "ek/mem/heap.h"
#    include "ek/core/arch.h"

struct ek_os_msgq
{
    ek_list_node_t recv_list; /**< 队列空时阻塞的接收者链表，按线程有效优先级升序 */
    ek_list_node_t send_list; /**< 队列满时阻塞的发送者链表，按线程有效优先级升序 */
    size_t item_size; /**< 单条消息字节数，同时作为槽步长 */
    size_t cap; /**< 队列深度（槽位总数） */
    size_t count; /**< 当前消息条数 */
    size_t head; /**< 下一个写入槽下标 */
    size_t tail; /**< 下一个读取槽下标 */
    uint8_t *buf; /**< 数据槽区，cap * item_size 字节，位于控制块之后 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                 ((uintptr_t)0x4D534751UL)
#    define MSGQ_HDR              ((size_t)EK_OS_MSGQ_HDR_SIZE)
#    define MSGQ_FROM_BUF(buf)    ((ek_os_msgq_t *)(uintptr_t)((uintptr_t)(buf) + MSGQ_HDR))
#    define MSGQ_TO_BUF(mq)       ((void *)(uintptr_t)((uintptr_t)(mq) - MSGQ_HDR))
#    define MSGQ_GET_MAGIC(mq)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(mq) - MSGQ_HDR))
#    define MSGQ_SET_MAGIC(mq, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(mq) - MSGQ_HDR) = (uintptr_t)(v))

static_assert(MSGQ_HDR + sizeof(ek_os_msgq_t) <= sizeof(void *) * 12U, "EK_OS_MSGQ_STATIC_BUF_SIZE overhead too small");
static_assert(alignof(ek_os_msgq_t) <= EK_OS_MSGQ_STATIC_ALIGN,
              "ek_os_msgq_t alignment exceeds EK_OS_MSGQ_STATIC_ALIGN");

static bool _msgq_setup(ek_os_msgq_t *mq, size_t item_size, size_t depth, bool owned)
{
    mq->mem_owned = owned;
    mq->item_size = item_size;
    mq->cap = depth;
    mq->count = 0;
    mq->head = 0;
    mq->tail = 0;
    mq->buf = (uint8_t *)EK_ALIGN_UP((uintptr_t)(mq + 1), 8U);
    ek_list_init(&mq->recv_list);
    ek_list_init(&mq->send_list);

    return true;
}

ek_os_msgq_t *ek_os_msgq_create(const size_t item_size, const size_t depth)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!item_size || !depth) return ek_err_ptr(-EINVAL);
    if (depth > SIZE_MAX / item_size) return ek_err_ptr(-EINVAL);

    size_t slots = item_size * depth;
    size_t overhead = sizeof(ek_os_msgq_t) + 7U;
    if (slots > SIZE_MAX - overhead) return ek_err_ptr(-EINVAL);

    ek_os_msgq_t *mq = ek_malloc(overhead + slots);
    if (!mq) return ek_err_ptr(-ENOMEM);

    _msgq_setup(mq, item_size, depth, true);

    return mq;
}

ek_os_msgq_t *ek_os_msgq_create_static(const size_t item_size, const size_t depth, void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!item_size || !depth || !buf) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_MSGQ_STATIC_ALIGN) return ek_err_ptr(-EINVAL);
    if (depth > SIZE_MAX / item_size) return ek_err_ptr(-EINVAL);
    if (size < EK_OS_MSGQ_STATIC_BUF_SIZE(item_size, depth)) return ek_err_ptr(-EINVAL);

    ek_os_msgq_t *mq = MSGQ_FROM_BUF(buf);
    MSGQ_SET_MAGIC(mq, MAGIC);
    _msgq_setup(mq, item_size, depth, false);

    return mq;
}

static inline bool _msgq_valid(const ek_os_msgq_t *msgq)
{
    if (ek_is_err_or_null(msgq)) return false;
    if (msgq->mem_owned) return true;
    return MSGQ_GET_MAGIC(msgq) == MAGIC;
}

void ek_os_msgq_destroy(ek_os_msgq_t *msgq)
{
    if (ek_arch_in_isr()) return;
    if (!_msgq_valid(msgq)) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = msgq->mem_owned;

    bool woke = os_waitq_wake_all_locked(&msgq->send_list, -ECANCELED);
    woke = os_waitq_wake_all_locked(&msgq->recv_list, -ECANCELED) || woke;
    if (woke) os_sched_reschedule_locked();
    if (!owned) MSGQ_SET_MAGIC(msgq, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(msgq);
}

static inline uint64_t _calc_deadline(uint64_t now, int64_t timeout)
{
    uint64_t rel = (uint64_t)timeout;
    return (rel > UINT64_MAX - now) ? UINT64_MAX : (now + rel);
}

int ek_os_msgq_send(ek_os_msgq_t *msgq, const void *item, int64_t timeout)
{
    if (!_msgq_valid(msgq)) return -ENOENT;
    if (!item) return -EINVAL;

    if (ek_arch_in_isr()) timeout = 0;
    else
    {
        os_thread_t *cur = os_sched_current_thread();
        if (!cur || os_thread_is_idle(cur)) return -EPERM;
    }

    bool has_deadline = false;
    uint64_t deadline = 0ULL;

    for (;;)
    {
        uint32_t flags = ek_os_kernel_spin_lock();

        if (msgq->count < msgq->cap)
        {
            memcpy(msgq->buf + msgq->head * msgq->item_size, item, msgq->item_size);
            msgq->head = EK_INC_MOD(msgq->head, msgq->cap);
            msgq->count++;

            bool woke = os_waitq_wake_one_locked(&msgq->recv_list, 0);
            if (woke) os_sched_reschedule_locked();
            ek_os_kernel_spin_unlock(flags);
            return 0;
        }

        if (!timeout)
        {
            ek_os_kernel_spin_unlock(flags);
            return -EAGAIN;
        }

        int64_t wait = timeout;
        if (timeout > 0)
        {
            uint64_t now = os_timeout_now();
            if (!has_deadline)
            {
                deadline = _calc_deadline(now, timeout);
                has_deadline = true;
            }
            else if (now >= deadline)
            {
                ek_os_kernel_spin_unlock(flags);
                return -ETIMEDOUT;
            }
            else
            {
                uint64_t rem = deadline - now;
                wait = (rem > (uint64_t)INT64_MAX) ? INT64_MAX : (int64_t)rem;
            }
        }

        int err = os_waitq_wait_locked(&msgq->send_list, wait, flags);
        if (err < 0) return err;
    }
}

int ek_os_msgq_recv(ek_os_msgq_t *msgq, void *item, int64_t timeout)
{
    if (ek_arch_in_isr()) return -EPERM;
    if (!_msgq_valid(msgq)) return -ENOENT;
    if (!item) return -EINVAL;

    os_thread_t *cur = os_sched_current_thread();
    if (!cur || os_thread_is_idle(cur)) return -EPERM;

    bool has_deadline = false;
    uint64_t deadline = 0ULL;

    for (;;)
    {
        uint32_t flags = ek_os_kernel_spin_lock();

        if (msgq->count)
        {
            memcpy(item, msgq->buf + msgq->tail * msgq->item_size, msgq->item_size);
            msgq->tail = EK_INC_MOD(msgq->tail, msgq->cap);
            msgq->count--;

            bool woke = os_waitq_wake_one_locked(&msgq->send_list, 0);
            if (woke) os_sched_reschedule_locked();
            ek_os_kernel_spin_unlock(flags);
            return 0;
        }

        if (!timeout)
        {
            ek_os_kernel_spin_unlock(flags);
            return -EAGAIN;
        }

        int64_t wait = timeout;
        if (timeout > 0)
        {
            uint64_t now = os_timeout_now();
            if (!has_deadline)
            {
                deadline = _calc_deadline(now, timeout);
                has_deadline = true;
            }
            else if (now >= deadline)
            {
                ek_os_kernel_spin_unlock(flags);
                return -ETIMEDOUT;
            }
            else
            {
                uint64_t rem = deadline - now;
                wait = (rem > (uint64_t)INT64_MAX) ? INT64_MAX : (int64_t)rem;
            }
        }

        int err = os_waitq_wait_locked(&msgq->recv_list, wait, flags);
        if (err < 0) return err;
    }
}

int ek_os_msgq_count(ek_os_msgq_t *msgq)
{
    if (!_msgq_valid(msgq)) return -ENOENT;

    uint32_t flags = ek_os_kernel_spin_lock();
    int count = (int)msgq->count;
    ek_os_kernel_spin_unlock(flags);

    return count;
}

#endif /* EKCFG_OS == 1 */
