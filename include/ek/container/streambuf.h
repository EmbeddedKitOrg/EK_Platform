/**
 * @file streambuf.h
 * @brief 无锁 SPSC 字节流环形缓冲区（Stream Buffer，参考 Linux kfifo）
 * @author N1netyNine99
 */

#ifndef EK_STREAMBUF_H
#define EK_STREAMBUF_H

#include "ek/conf_internal.h"
#include "ek/core/atomic.h"
#include "ek/core/def.h"
#include "ek/core/err.h"

#if EKCFG_STREAMBUF == 1

typedef struct ek_streambuf ek_streambuf_t;

/**
 * @brief 字节流环形缓冲区控制块
 */
struct ek_streambuf
{
    bool mem_owned; /**< true 表示由堆分配，destroy 时释放；false 表示位于调用者缓冲区 */
    ek_atomic_size_t in; /**< 写游标（仅生产者修改，单调递增） */
    ek_atomic_size_t out; /**< 读游标（仅消费者修改，单调递增） */
    size_t mask; /**< cap - 1（cap 必须为 2 的幂且 >= 2） */
    uint8_t data[]; /**< 柔性字节存储区 */
};

#    ifdef __cplusplus
extern "C"
{
#    endif /* __cplusplus */

/**
 * @brief 静态创建字节流环形缓冲区所需的最小缓冲区字节数
 * @param cap 缓冲区容量（字节数，必须为 2 的幂且 >= 2）
 *
 * 缓冲区前部预留按 alignof(ek_streambuf_t) 对齐的生命周期标记头，
 * 后接控制块与连续字节存储区。缓冲区起始地址必须按 alignof(ek_streambuf_t) 对齐。
 */
#    define EK_STREAMBUF_STATIC_BUF_SIZE(cap) \
        (EK_ALIGN_UP(sizeof(uint32_t), alignof(ek_streambuf_t)) + sizeof(ek_streambuf_t) + (size_t)(cap))

/**
 * @brief 声明一个满足对齐与容量要求的静态字节流环形缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_streambuf_create_static()）
 * @param cap  缓冲区容量（字节数，必须为 2 的幂且 >= 2）
 */
#    define EK_STREAMBUF_STATIC_BUF(name, cap) \
        uint8_t name[EK_STREAMBUF_STATIC_BUF_SIZE(cap)] __EK_ALIGNED(alignof(ek_streambuf_t))

/**
 * @brief 动态创建字节流环形缓冲区
 * @param cap 缓冲区容量（字节数，必须为 2 的幂且 >= 2）
 * @return 成功返回缓冲区句柄，失败返回 ek_err_ptr(-EINVAL / -ENOMEM)
 *
 * @note 控制块与数据区由内核堆一次分配，使用完毕后需调用 ek_streambuf_destroy() 释放。
 */
ek_streambuf_t *ek_streambuf_create(size_t cap);

/**
 * @brief 在调用者提供的缓冲区上静态创建字节流环形缓冲区
 * @param buf  缓冲区起始地址，必须按 alignof(ek_streambuf_t) 对齐
 * @param size 缓冲区字节数，不得小于 EK_STREAMBUF_STATIC_BUF_SIZE(cap)
 * @param cap  缓冲区容量（字节数，必须为 2 的幂且 >= 2）
 * @return 成功返回缓冲区句柄，失败返回 ek_err_ptr(-EINVAL)
 *
 * @note 缓冲区由调用者持有；ek_streambuf_destroy() 只清除生命周期标记，不会释放缓冲区。
 */
ek_streambuf_t *ek_streambuf_create_static(void *buf, size_t size, size_t cap);

/**
 * @brief 销毁字节流环形缓冲区
 * @param sb 字节流环形缓冲区句柄（无效或已销毁时静默忽略）
 *
 * @note 动态对象释放堆内存，静态对象清除内部生命周期标记。
 */
void ek_streambuf_destroy(ek_streambuf_t *sb);

/**
 * @brief 销毁字节流环形缓冲区并将句柄指针置为 NULL
 * @param sb_ptr 缓冲区句柄变量（左值，不可带副作用）
 */
#    define ek_streambuf_destroy_safely(sb_ptr) \
        do                                      \
        {                                       \
            ek_streambuf_destroy(sb_ptr);       \
            (sb_ptr) = NULL;                    \
        } while (0)

/**
 * @brief 向字节流缓冲区追加写入一段数据（无锁 SPSC 生产者侧调用）
 * @param sb   字节流环形缓冲区句柄
 * @param buf  待写入的数据源缓冲区指针
 * @param size 期望写入的字节数
 * @return 实际写入的字节数（空闲空间不足时按可用空间截断；参数非法返回 0）
 *
 * @note 严格满足单生产者约束，允许在单生产者线程或中断上下文调用。
 */
size_t ek_streambuf_write(ek_streambuf_t *sb, const void *buf, size_t size);

/**
 * @brief 从字节流缓冲区读取并消费一段数据（无锁 SPSC 消费者侧调用）
 * @param sb   字节流环形缓冲区句柄
 * @param buf  接收数据的目标缓冲区指针
 * @param size 期望读取的字节数
 * @return 实际读取的字节数（可读数据不足时按当前已用字节截断；参数非法返回 0）
 *
 * @note 严格满足单消费者约束，允许在单消费者线程或中断上下文调用。
 */
size_t ek_streambuf_read(ek_streambuf_t *sb, void *buf, size_t size);

/**
 * @brief 查看字节流缓冲区前部数据但不推进读游标（消费者侧调用）
 * @param sb   字节流环形缓冲区句柄
 * @param buf  接收查看数据的目标缓冲区指针
 * @param size 期望查看的字节数
 * @return 实际拷贝的字节数（不会消费数据；参数非法返回 0）
 */
size_t ek_streambuf_peek(const ek_streambuf_t *sb, void *buf, size_t size);

/**
 * @brief 跳过并丢弃字节流缓冲区前部最多 size 字节（消费者侧调用）
 * @param sb   字节流环形缓冲区句柄
 * @param size 期望丢弃的字节数
 * @return 实际丢弃的字节数（参数非法返回 0）
 *
 * @note 仅修改 out 游标，在 SPSC 并发下比 reset() 安全，适合清空 RX 缓冲或配合 read_linear() 使用。
 */
size_t ek_streambuf_skip(ek_streambuf_t *sb, size_t size);

/**
 * @brief 获取字节流缓冲区总容量（字节数）
 * @param sb 字节流环形缓冲区句柄
 * @return 缓冲区总容量；句柄无效或已销毁时返回 0
 */
size_t ek_streambuf_cap(const ek_streambuf_t *sb);

/**
 * @brief 获取字节流缓冲区当前已用字节数
 * @param sb 字节流环形缓冲区句柄
 * @return 当前可读字节数；句柄无效或已销毁时返回 0
 */
size_t ek_streambuf_used(const ek_streambuf_t *sb);

/**
 * @brief 获取字节流缓冲区当前剩余可写字节数
 * @param sb 字节流环形缓冲区句柄
 * @return 当前空闲字节数；句柄无效或已销毁时返回 0
 */
size_t ek_streambuf_avail(const ek_streambuf_t *sb);

/**
 * @brief 判断字节流缓冲区是否为空
 * @param sb 字节流环形缓冲区句柄
 * @return true 缓冲区为空、句柄无效或已销毁；false 至少有 1 字节可读
 */
bool ek_streambuf_is_empty(const ek_streambuf_t *sb);

/**
 * @brief 判断字节流缓冲区是否已满
 * @param sb 字节流环形缓冲区句柄
 * @return true 缓冲区已满；false 未满、句柄无效或已销毁
 */
bool ek_streambuf_is_full(const ek_streambuf_t *sb);

/**
 * @brief 将缓冲区读写游标同时归零（逻辑清空）
 * @param sb 字节流环形缓冲区句柄
 *
 * @note 非并发安全：会同时修改 in 与 out 游标，仅可在无并发收发时调用；
 *       SPSC 运行期间请由消费者侧调用 ek_streambuf_skip(sb, ek_streambuf_used(sb))。
 */
void ek_streambuf_reset(ek_streambuf_t *sb);

/**
 * @brief 获取当前连续可读线性区地址与长度（零拷贝，供 DMA TX 等外设使用）
 * @param sb  字节流环形缓冲区句柄
 * @param ptr 输出参数，用于接收连续可读数据起始地址（空时置为 NULL）
 * @return 当前从 out 到缓冲区末尾连续可读的字节数（0 表示空或参数非法）
 *
 * @note 不会推进 out 游标；DMA 发送完成后需调用 ek_streambuf_skip() 释放已发送字节。
 */
size_t ek_streambuf_read_linear(const ek_streambuf_t *sb, const uint8_t **ptr);

/**
 * @brief 获取当前连续可写线性区地址与长度（零拷贝，供 DMA RX 等外设使用）
 * @param sb  字节流环形缓冲区句柄
 * @param ptr 输出参数，用于接收连续可写空闲区起始地址（满时置为 NULL）
 * @return 当前从 in 到缓冲区末尾连续可写的字节数（0 表示满或参数非法）
 *
 * @note 不会推进 in 游标；DMA 写入完成后需调用 ek_streambuf_commit() 提交已写入字节数。
 */
size_t ek_streambuf_write_linear(ek_streambuf_t *sb, uint8_t **ptr);

/**
 * @brief 提交已直接写入线性区的数据长度（推进写游标 in）
 * @param sb   字节流环形缓冲区句柄
 * @param size 实际已写入 data 的字节数（不得超过可用空闲空间，超出会按 avail 截断）
 * @return 实际提交推进的字节数（参数非法或无空闲空间时返回 0）
 *
 * @note 配合 ek_streambuf_write_linear() 使用，采用 release 语义发布新写入的数据。
 */
size_t ek_streambuf_commit(ek_streambuf_t *sb, size_t size);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一个字节流环形缓冲区并自动注册初始化
 * @param handle 缓冲区句柄变量名（ek_streambuf_t *）
 * @param cap    缓冲区容量（字节数，必须为编译期 2 的幂常量且 >= 2）
 *
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前不可使用。
 */
#        define EK_DEFINE_STREAMBUF(handle, cap)                                                                   \
            static_assert(((cap) >= 2U) && (((cap) & ((cap) - 1U)) == 0U), "'cap' must be a power of 2");          \
            static union                                                                                           \
            {                                                                                                      \
                ek_streambuf_t sb; /* 把 union 对齐抬到 alignof(ek_streambuf_t) */                                 \
                uint8_t storage[EK_STREAMBUF_STATIC_BUF_SIZE(cap)];                                                \
            } handle##_mem;                                                                                        \
            ek_streambuf_t *handle;                                                                                \
            static int _static_alloc_init_##handle(void)                                                           \
            {                                                                                                      \
                ek_streambuf_t *tmp =                                                                              \
                    ek_streambuf_create_static(handle##_mem.storage, sizeof(handle##_mem.storage), (size_t)(cap)); \
                if (ek_is_err(tmp))                                                                                \
                {                                                                                                  \
                    handle = NULL;                                                                                 \
                    return ek_ptr_err(tmp);                                                                        \
                }                                                                                                  \
                handle = tmp;                                                                                      \
                return 0;                                                                                          \
            }                                                                                                      \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_STREAMBUF, _static_alloc_init_##handle)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif /* __cplusplus */

#endif /* EKCFG_STREAMBUF == 1 */

#endif // EK_STREAMBUF_H
