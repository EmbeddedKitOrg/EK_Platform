/**
 * @file fifo.c
 * @brief RTOS 侵入式零拷贝 FIFO 队列实现
 * @author N1netyNine99
 */

#include "ek/os/fifo.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/arch.h"
#    include "ek/mem/heap.h"
#    include "ek/os/kernel.h"

struct ek_os_fifo
{
    ek_os_fifo_node_t *head; /**< 队头指针（下一个出队元素） */
    ek_os_fifo_node_t *tail; /**< 队尾指针（用于 O(1) 尾插） */
    ek_list_node_t wait_list; /**< 队列空时阻塞的接收者链表，按线程有效优先级升序 */
    bool mem_owned; /**< true 表示控制块由内核堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
};

#    define MAGIC                   ((uintptr_t)0x4649464FUL)
#    define FIFO_HDR                (sizeof(void *))
#    define FIFO_FROM_BUF(buf)      ((ek_os_fifo_t *)(uintptr_t)((uintptr_t)(buf) + FIFO_HDR))
#    define FIFO_TO_BUF(fifo)       ((void *)(uintptr_t)((uintptr_t)(fifo) - FIFO_HDR))
#    define FIFO_GET_MAGIC(fifo)    (*(const uintptr_t *)(uintptr_t)((uintptr_t)(fifo) - FIFO_HDR))
#    define FIFO_SET_MAGIC(fifo, v) (*(uintptr_t *)(uintptr_t)((uintptr_t)(fifo) - FIFO_HDR) = (uintptr_t)(v))

static_assert(FIFO_HDR + sizeof(ek_os_fifo_t) <= EK_OS_FIFO_STATIC_BUF_SIZE, "EK_OS_FIFO_STATIC_BUF_SIZE is too small");
static_assert(alignof(ek_os_fifo_t) <= EK_OS_FIFO_STATIC_ALIGN,
              "ek_os_fifo_t alignment exceeds EK_OS_FIFO_STATIC_ALIGN");

ek_os_fifo_t *ek_os_fifo_create(void)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);

    ek_os_fifo_t *fifo = ek_malloc(sizeof(*fifo));
    if (!fifo) return ek_err_ptr(-ENOMEM);

    fifo->mem_owned = true;
    fifo->head = fifo->tail = NULL;
    ek_list_init(&fifo->wait_list);

    return fifo;
}

ek_os_fifo_t *ek_os_fifo_create_static(void *buf, size_t size)
{
    if (ek_arch_in_isr()) return ek_err_ptr(-EPERM);
    if (!buf || size < EK_OS_FIFO_STATIC_BUF_SIZE) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % EK_OS_FIFO_STATIC_ALIGN) return ek_err_ptr(-EINVAL);

    ek_os_fifo_t *fifo = FIFO_FROM_BUF(buf);

    fifo->mem_owned = false;
    fifo->head = fifo->tail = NULL;
    ek_list_init(&fifo->wait_list);
    FIFO_SET_MAGIC(fifo, MAGIC);

    return fifo;
}

static inline bool _fifo_valid(const ek_os_fifo_t *fifo)
{
    if (ek_is_err_or_null(fifo)) return false;
    if (!fifo->mem_owned) return FIFO_GET_MAGIC(fifo) == MAGIC;
    return true;
}

void ek_os_fifo_destroy(ek_os_fifo_t *fifo)
{
    if (ek_arch_in_isr()) return;
    if (!_fifo_valid(fifo)) return;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool owned = fifo->mem_owned;
    bool woke = os_waitq_wake_all_locked(&fifo->wait_list, -ECANCELED);
    if (woke) os_sched_reschedule_locked();

    if (!owned) FIFO_SET_MAGIC(fifo, 0U);

    ek_os_kernel_spin_unlock(flags);

    if (owned) ek_free(fifo);
}

int ek_os_fifo_put(ek_os_fifo_t *fifo, void *data)
{
    if (!_fifo_valid(fifo)) return -ENOENT;
    if (!data || ((uintptr_t)data % alignof(ek_os_fifo_node_t))) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    if (!ek_list_is_empty(&fifo->wait_list))
    {
        os_thread_t *thrd = EK_CONTAINER_OF(ek_list_get_first(&fifo->wait_list), os_thread_t, wait.node);
        thrd->wait.data = data;

        bool woke = os_waitq_wake_one_locked(&fifo->wait_list, 0);
        if (woke) os_sched_reschedule_locked();

        ek_os_kernel_spin_unlock(flags);
        return 0;
    }

    ek_os_fifo_node_t *node = (ek_os_fifo_node_t *)data;
    node->next = NULL;

    if (fifo->tail) fifo->tail->next = node;
    else fifo->head = node;
    fifo->tail = node;

    ek_os_kernel_spin_unlock(flags);
    return 0;
}

int ek_os_fifo_get(ek_os_fifo_t *fifo, void **data, int64_t timeout)
{
    if (ek_arch_in_isr() && timeout) return -EPERM;
    if (!_fifo_valid(fifo)) return -ENOENT;
    if (!data) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();

    if (fifo->head)
    {
        ek_os_fifo_node_t *node = fifo->head;
        fifo->head = node->next;
        if (!fifo->head) fifo->tail = NULL;
        node->next = NULL;

        ek_os_kernel_spin_unlock(flags);
        *data = node;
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

    cur->wait.data = NULL;
    int err = os_waitq_wait_locked(&fifo->wait_list, timeout, flags);
    if (!err) *data = cur->wait.data;

    return err;
}

int ek_os_fifo_peek(const ek_os_fifo_t *fifo, void **data)
{
    if (!_fifo_valid(fifo)) return -ENOENT;
    if (!data) return -EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();
    ek_os_fifo_node_t *node = fifo->head;
    ek_os_kernel_spin_unlock(flags);

    if (!node) return -EAGAIN;

    *data = node;
    return 0;
}

bool ek_os_fifo_is_empty(const ek_os_fifo_t *fifo)
{
    if (!_fifo_valid(fifo)) return true;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool empty = !fifo->head;
    ek_os_kernel_spin_unlock(flags);

    return empty;
}

#endif /* EKCFG_OS == 1 */
