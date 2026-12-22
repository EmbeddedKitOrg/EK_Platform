/**
 * @file slab.h
 * @brief 固定块大小分配器（Slab）
 * @author N1netyNine99
 *
 * 提供基于侵入式空闲链表与懒初始化（lazy-init）的 O(1) 定长块分配器：
 * - 初始化、分配、释放均为严格 O(1)，每块零额外元数据开销，无外部碎片
 * - 内置关中断临界区保护，允许在线程与中断上下文安全调用
 * - 支持手动静态创建（ek_slab_create()）与链接器段自动注册（EK_DEFINE_SLAB / EK_DEFINE_SLAB_IN）
 */

#ifndef EK_SLAB_H
#define EK_SLAB_H

#include "ek/conf_internal.h"

#if EKCFG_SLAB == 1

#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/* ========== 类型定义 ========== */

/**
 * @brief 侵入式空闲链表节点类型（复用空闲块首部 sizeof(void *) 字节）
 */
typedef struct ek_slab_node ek_slab_node_t;

/**
 * @brief 固定块分配器控制块类型
 */
typedef struct ek_slab ek_slab_t;

/**
 * @brief 侵入式空闲单链表节点结构
 */
struct ek_slab_node
{
    struct ek_slab_node *next; /**< 指向下一个已归还的空闲块 */
};

/**
 * @brief 固定块分配器控制块
 */
struct ek_slab
{
    uint32_t magic; /**< 生命周期标记（有效时为固定魔数，销毁后清零） */
    uint8_t *pool_start; /**< 数据区起始地址 */
    size_t stride; /**< 单块步长（字节，已满足对齐与节点大小要求） */
    size_t total; /**< 总块数 */
    size_t used; /**< 当前已分配块数 */
    size_t bump; /**< 懒初始化切分水位线（同时为历史最高并发占用块数） */
    ek_slab_node_t *free_list; /**< 已归还空闲块的侵入式单链表表头 */
};

/* ========== 缓冲区辅助宏 ========== */

#    define _EK_SLAB_ALIGN(type)  ((alignof(type) > alignof(ek_slab_node_t)) ? alignof(type) : alignof(ek_slab_node_t))
#    define _EK_SLAB_RAW_SZ(type) ((sizeof(type) > sizeof(ek_slab_node_t)) ? sizeof(type) : sizeof(ek_slab_node_t))

/**
 * @brief 计算指定元素类型在 slab 中的单块对齐步长（编译期常量）
 * @param type 存储的元素数据类型
 * @return 满足 >= sizeof(ek_slab_node_t) 且按 max(alignof(type), alignof(ek_slab_node_t)) 对齐的步长（字节）
 */
#    define EK_SLAB_STRIDE(type) EK_ALIGN_UP(_EK_SLAB_RAW_SZ(type), _EK_SLAB_ALIGN(type))

/**
 * @brief 声明一个满足类型与链表节点对齐要求的静态 slab 数据区缓冲区
 * @param name  缓冲区变量名（uint8_t 数组，可直接传给 ek_slab_create()）
 * @param type  存储的元素数据类型
 * @param count 缓冲区可容纳的总块数
 */
#    define EK_SLAB_STATIC_BUF(name, type, count) \
        uint8_t name[EK_SLAB_STRIDE(type) * (size_t)(count)] __EK_ALIGNED(_EK_SLAB_ALIGN(type))

/* ========== 生命周期与分配操作 ========== */

/**
 * @brief 初始化固定块分配器（懒初始化，不遍历写入数据区，复杂度 O(1)）
 * @param slab   调用者持有的控制块指针
 * @param start  数据区起始地址，须按 alignof(ek_slab_node_t) 对齐（推荐用 EK_SLAB_STATIC_BUF 声明）
 * @param stride 单块步长（字节），须 >= sizeof(ek_slab_node_t) 且为 alignof(ek_slab_node_t) 的整数倍（推荐使用 EK_SLAB_STRIDE）
 * @param count  总块数（须大于 0，且 stride * count 不得溢出）
 * @return 0 成功
 * @retval -EINVAL 参数为空、未对齐、步长非法或总大小溢出
 *
 * @note 控制块与数据区由调用者持有，ek_slab_destroy() 仅清除生命周期标记，不会释放外部内存。
 */
int ek_slab_create(ek_slab_t *slab, void *start, size_t stride, size_t count);

/**
 * @brief 销毁固定块分配器（清除生命周期标记与控制字段，拒绝后续访问）
 * @param slab 控制块指针（传入 NULL 时直接返回）
 *
 * @note 允许在中断上下文调用；不会释放调用者持有的控制块与数据区缓冲区。
 */
void ek_slab_destroy(ek_slab_t *slab);

/**
 * @brief 从 slab 分配一个固定大小内存块（复杂度 O(1)）
 * @param slab 控制块指针
 * @return 成功返回内存块地址，已满或句柄无效/已销毁返回 NULL
 *
 * @note 优先复用已归还的空闲链表块；链表为空时从 bump 水位线切出全新块。
 * @note 允许在线程与中断上下文调用。
 */
void *ek_slab_alloc(ek_slab_t *slab);

/**
 * @brief 将内存块归还到 slab 空闲链表（复杂度 O(1)）
 * @param slab 控制块指针
 * @param ptr  要归还的块地址（必须属于同一个 slab 且按 stride 对齐；传入 NULL、越界或未对齐地址时直接忽略）
 *
 * @note 允许在线程与中断上下文调用。
 * @warning 请勿对同一块内存重复释放（double-free），否则会破坏空闲链表结构。
 */
void ek_slab_free(ek_slab_t *slab, void *ptr);

/**
 * @brief 归还内存块并将指针变量置为 NULL，避免悬空指针
 * @param slab 控制块指针
 * @param ptr  指向待归还内存块的可修改指针变量（左值，不能是带副作用的表达式）
 */
#    define ek_slab_free_safely(slab, ptr) \
        do                                 \
        {                                  \
            ek_slab_free((slab), (ptr));   \
            (ptr) = NULL;                  \
        } while (0)

/* ========== 状态查询 ========== */

/**
 * @brief 查询 slab 的总块数
 * @param slab 控制块指针
 * @return 总块数；句柄无效或已销毁返回 0
 *
 * @note 允许在中断上下文调用。
 */
size_t ek_slab_total(const ek_slab_t *slab);

/**
 * @brief 查询 slab 当前已分配块数
 * @param slab 控制块指针
 * @return 已分配块数；句柄无效或已销毁返回 0
 *
 * @note 允许在中断上下文调用。
 */
size_t ek_slab_used(const ek_slab_t *slab);

/**
 * @brief 查询 slab 当前空闲块数
 * @param slab 控制块指针
 * @return 空闲块数；句柄无效或已销毁返回 0
 *
 * @note 允许在中断上下文调用。
 */
size_t ek_slab_unused(const ek_slab_t *slab);

/**
 * @brief 查询 slab 历史最高并发占用块数（高水位，即已切分水位 bump）
 * @param slab 控制块指针
 * @return 历史峰值块数；句柄无效或已销毁返回 0
 *
 * @note 允许在中断上下文调用，可用于评估并裁剪块数量配置。
 */
size_t ek_slab_peak(const ek_slab_t *slab);

/* ========== 静态声明与自动注册 ========== */

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

#        define _EK_DEFINE_SLAB_INIT(handle, type, count)                                                     \
            static ek_slab_t handle##_obj;                                                                    \
            ek_slab_t *handle;                                                                                \
            static int _static_alloc_init_##handle(void)                                                      \
            {                                                                                                 \
                int err = ek_slab_create(&handle##_obj, handle##_mem, EK_SLAB_STRIDE(type), (size_t)(count)); \
                if (!err) handle = &handle##_obj;                                                             \
                return err;                                                                                   \
            }                                                                                                 \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_SLAB, _static_alloc_init_##handle)

/**
 * @brief 静态声明一个固定块分配器并自动注册初始化（数据区位于默认 .bss 段）
 * @param handle 分配器句柄变量名（ek_slab_t *，跨文件可通过 extern ek_slab_t *handle; 引用）
 * @param type   存储的元素数据类型
 * @param count  总块数（编译期常量，须大于 0）
 *
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前为 NULL，不可提前使用。
 */
#        define EK_DEFINE_SLAB(handle, type, count)                        \
            static_assert((count) > 0U, "'count' must be greater than 0"); \
            static EK_SLAB_STATIC_BUF(handle##_mem, type, count);          \
            _EK_DEFINE_SLAB_INIT(handle, type, count)

/**
 * @brief 静态声明一个数据区位于指定链接器段的固定块分配器并自动注册初始化
 * @param handle  分配器句柄变量名（ek_slab_t *，控制块与句柄指针位于默认 .bss，数据区位于 section）
 * @param type    存储的元素数据类型
 * @param count   总块数（编译期常量，须大于 0）
 * @param section 目标链接器段名字符串字面量（如 ".tcmram"、".sdram0_data"）
 *
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 得益于懒初始化，ek_static_alloc_init() 不会提前读写 section；仅需保证首次 ek_slab_alloc() 前该存储区已就绪。
 */
#        define EK_DEFINE_SLAB_IN(handle, type, count, section)                         \
            static_assert((count) > 0U, "'count' must be greater than 0");              \
            static EK_SLAB_STATIC_BUF(handle##_mem, type, count) __EK_SECTION(section); \
            _EK_DEFINE_SLAB_INIT(handle, type, count)

#    endif /* EKCFG_STATIC_ALLOC == 1 */

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_SLAB == 1 */

#endif /* EK_SLAB_H */
