/**
 * @file heap.h
 * @brief 内存管理接口
 * @author N1netyNine99
 *
 * 提供基于按实例参数化 TLSF 算法的动态内存分配功能，支持全局默认堆与
 * 独立命名堆实例（ek_heap_create_static() / EK_DEFINE_HEAP*）。
 */

#ifndef EK_HEAP_H
#define EK_HEAP_H

#include "ek/core/def.h"
#include "ek/core/err.h"
#include "ek/conf_internal.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief 从默认内存堆分配内存（弱函数）
 * @param size 要分配的内存大小（字节）
 * @return 分配的内存指针
 * @retval NULL 分配失败或在 RTOS 中断上下文中调用
 */
void *ek_malloc(size_t size);

/**
 * @brief 重新分配内存大小（弱函数）
 * @param ptr 原内存指针
 * @param size 新的内存大小（字节）
 * @return 重新分配后的内存指针
 * @retval NULL 分配失败或在 RTOS 中断上下文中调用
 */
void *ek_realloc(void *ptr, size_t size);

/**
 * @brief 释放内存到默认内存堆（弱函数）
 * @param ptr 要释放的内存指针（传入 NULL 或在 RTOS 中断上下文中调用时直接返回）
 */
void ek_free(void *ptr);

/**
 * @brief 释放内存并将指针变量置为 NULL，避免悬空指针
 * @param ptr 指向待释放内存的可修改指针变量（左值，不能是带副作用的表达式或二级指针地址）
 */
#ifndef ek_free_safely
#    define ek_free_safely(ptr) \
        do                      \
        {                       \
            ek_free((ptr));     \
            ptr = NULL;         \
        } while (0)
#endif

#if EKCFG_HEAP_TLSF == 1

#    include "../../third_party/tlsf/tlsf.h"

/* ========== 独立内存堆类型 ========== */

/**
 * @brief 独立 TLSF 内存堆实例句柄类型
 */
typedef struct ek_heap ek_heap_t;
typedef struct ek_heap_cfg ek_heap_cfg_t;
typedef struct ek_heap_stat ek_heap_stat_t;

/**
 * @brief 独立 TLSF 内存堆控制块
 */
struct ek_heap
{
    uint32_t magic; /**< 生命周期标记（有效时为固定魔数，销毁后清零） */
    tlsf_t tlsf; /**< 底层 TLSF 控制块句柄 */
    size_t total_size; /**< 主内存池初始可用总字节数（不含 ek_heap_t 与 TLSF 控制块开销） */
};

/**
 * @brief 独立内存堆按实例配置参数（字段填 0 表示按缓冲区大小自动推导）
 */
struct ek_heap_cfg
{
    size_t max_pool_size; /**< 允许管理的单池上限（字节）；0 表示按初始 size 自动推导 */
    uint8_t fl_index_max; /**< 显式指定 TLSF FL_INDEX_MAX (10..30)；0 表示按 max_pool_size 自动推导 */
    uint8_t sl_index_log2; /**< 显式指定 TLSF SL_INDEX_COUNT_LOG2 (1..5)；0 表示按 size 分档自动推导 */
};

/**
 * @brief 内存堆统计快照
 */
struct ek_heap_stat
{
    size_t total; /**< 主内存区初始可用总字节数（不含控制块开销） */
    size_t used; /**< 主池当前已用字节数 */
    size_t unused; /**< 主池当前空闲字节数 */
};

/**
 * @brief 声明一个满足对齐要求的静态内存堆缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_heap_create_static()）
 * @param size 缓冲区总字节数（包含 ek_heap_t 与 TLSF 控制块开销）
 */
#    define EK_HEAP_STATIC_BUF(name, size) uint8_t name[(size)] __EK_ALIGNED(alignof(ek_heap_t))

/* ========== 默认堆操作 ========== */

/**
 * @brief 初始化默认 TLSF 内存堆
 */
void ek_heap_init(void);

/**
 * @brief 销毁默认 TLSF 内存堆
 * @note RTOS 下不允许在中断上下文中调用
 */
void ek_heap_destory(void);

/**
 * @brief 获取默认内存堆的可用总字节数（不含 TLSF 控制块开销）
 * @return 默认内存堆总字节数
 */
size_t ek_heap_total_size(void);

/**
 * @brief 向默认 TLSF 堆追加一块内存池
 * @param ptr 内存池起始地址
 * @param size 内存池字节数
 * @return 成功返回内存池句柄，失败或在 RTOS 中断上下文中调用返回 NULL
 */
pool_t ek_heap_add_pool(void *ptr, size_t size);

/**
 * @brief 从默认 TLSF 堆移除指定内存池
 * @param pool 要移除的内存池句柄
 * @note RTOS 下不允许在中断上下文中调用
 */
void ek_heap_remove_pool(pool_t pool);

/**
 * @brief 查询默认堆主池中的空闲字节数
 * @return 空闲字节数；在 RTOS 中断上下文中调用返回 0
 */
size_t ek_heap_unused(void);

/**
 * @brief 查询默认堆主池中的已用字节数
 * @return 已用字节数；在 RTOS 中断上下文中调用返回 0
 */
size_t ek_heap_used(void);

/* ========== 独立堆实例操作 ========== */

/**
 * @brief 查询指定 TLSF 参数下创建独立堆所需的最小缓冲区总字节数
 * @param fl_index_max  TLSF FL_INDEX_MAX (10..30)，传 0 使用最小合法值 (10)
 * @param sl_index_log2 TLSF SL_INDEX_COUNT_LOG2 (1..5)，传 0 使用最小合法值 (1)
 * @return 包含 ek_heap_t 控制头、TLSF 控制块、池哨兵及最小空闲块的最小总字节数；参数非法返回 0
 */
size_t ek_heap_min_size(int fl_index_max, int sl_index_log2);

/**
 * @brief 获取全局默认堆对应的 ek_heap_t 句柄
 * @return 默认堆已初始化时返回其句柄，未初始化或已销毁时返回 NULL
 */
ek_heap_t *ek_heap_default(void);

/**
 * @brief 在调用者提供的缓冲区上静态创建独立 TLSF 内存堆（按 size 自动推导该实例的 FL/SL）
 * @param buf  缓冲区起始地址，必须按 alignof(ek_heap_t) 对齐（推荐用 EK_HEAP_STATIC_BUF 声明）
 * @param size 缓冲区总字节数（含控制头与 TLSF 控制块开销）
 * @return 成功返回独立堆句柄，失败返回 ek_err_ptr(-EINVAL)
 *
 * @note 每个独立堆实例拥有各自独立的 TLSF 索引参数，不受默认堆 EKCFG_HEAP_SIZE 限制。
 * @note 缓冲区由调用者持有；ek_heap_destroy() 仅清除生命周期标记，不会释放缓冲区。
 */
ek_heap_t *ek_heap_create_static(void *buf, size_t size);

/**
 * @brief 在调用者提供的缓冲区上按显式实例配置静态创建独立 TLSF 内存堆
 * @param buf  缓冲区起始地址，必须按 alignof(ek_heap_t) 对齐
 * @param size 缓冲区总字节数（含控制头与 TLSF 控制块开销）
 * @param cfg  实例配置指针（传 NULL 等价于 ek_heap_create_static()；各字段填 0 表示自动推导）
 * @return 成功返回独立堆句柄，失败返回 ek_err_ptr(-EINVAL)
 */
ek_heap_t *ek_heap_create_static_ex(void *buf, size_t size, const ek_heap_cfg_t *cfg);

/**
 * @brief 销毁独立 TLSF 内存堆（清除生命周期标记，拒绝后续访问）
 * @param heap 独立堆句柄
 * @note RTOS 下不允许在中断上下文中调用；传入 NULL 或已销毁句柄时直接返回
 */
void ek_heap_destroy(ek_heap_t *heap);

/**
 * @brief 销毁独立内存堆并将句柄变量置为 NULL
 * @param heap_ptr 指向独立堆句柄的可修改变量（左值）
 */
#    define ek_heap_destroy_safely(heap_ptr) \
        do                                   \
        {                                    \
            ek_heap_destroy((heap_ptr));     \
            (heap_ptr) = NULL;               \
        } while (0)

/**
 * @brief 从指定独立堆分配内存
 * @param heap 独立堆句柄
 * @param size 要分配的字节数
 * @return 成功返回内存指针，失败、句柄无效或在 RTOS 中断上下文中调用返回 NULL
 */
void *ek_heap_alloc(ek_heap_t *heap, size_t size);

/**
 * @brief 从指定独立堆分配并清零数组内存
 * @param heap  独立堆句柄
 * @param nmemb 元素个数
 * @param size  单个元素字节数
 * @return 成功返回已清零的内存指针，失败、乘积溢出、句柄无效或在 RTOS 中断上下文中调用返回 NULL
 */
void *ek_heap_calloc(ek_heap_t *heap, size_t nmemb, size_t size);

/**
 * @brief 从指定独立堆分配按指定边界对齐的内存
 * @param heap  独立堆句柄
 * @param align 对齐字节数（必须为 2 的幂且大于 0）
 * @param size  要分配的字节数
 * @return 成功返回满足对齐要求的内存指针，失败、参数非法或在 RTOS 中断上下文中调用返回 NULL
 */
void *ek_heap_memalign(ek_heap_t *heap, size_t align, size_t size);

/**
 * @brief 在指定独立堆中重新分配内存大小
 * @param heap 独立堆句柄
 * @param ptr  原内存指针（为 NULL 时等价于 ek_heap_alloc）
 * @param size 新的内存大小（为 0 且 ptr 非 NULL 时等价于 ek_heap_free 并返回 NULL）
 * @return 重新分配后的内存指针；失败时原块保持不变并返回 NULL
 */
void *ek_heap_realloc(ek_heap_t *heap, void *ptr, size_t size);

/**
 * @brief 释放内存回指定独立堆
 * @param heap 独立堆句柄
 * @param ptr  要释放的内存指针（必须由同一个 heap 分配；传入 NULL 或在 RTOS 中断上下文中调用时直接返回）
 */
void ek_heap_free(ek_heap_t *heap, void *ptr);

/**
 * @brief 释放指定独立堆上的内存并将指针变量置为 NULL
 * @param heap 独立堆句柄
 * @param ptr  指向待释放内存的可修改指针变量（左值）
 */
#    define ek_heap_free_safely(heap, ptr) \
        do                                 \
        {                                  \
            ek_heap_free((heap), (ptr));   \
            (ptr) = NULL;                  \
        } while (0)

/**
 * @brief 向指定独立堆追加一块内存池
 * @param heap 独立堆句柄
 * @param ptr  内存池起始地址（须满足 TLSF 对齐要求）
 * @param size 内存池字节数
 * @return 成功返回内存池句柄，失败、句柄无效或在 RTOS 中断上下文中调用返回 NULL
 */
pool_t ek_heap_pool_add(ek_heap_t *heap, void *ptr, size_t size);

/**
 * @brief 从指定独立堆移除指定内存池
 * @param heap 独立堆句柄
 * @param pool 要移除的内存池句柄
 * @note RTOS 下不允许在中断上下文中调用
 */
void ek_heap_pool_remove(ek_heap_t *heap, pool_t pool);

/**
 * @brief 查询指定独立堆主池的初始可用总字节数（不含控制头与 TLSF 控制块开销）
 * @param heap 独立堆句柄
 * @return 总字节数；句柄无效返回 0
 */
size_t ek_heap_get_total_size(const ek_heap_t *heap);

/**
 * @brief 查询指定独立堆主池中的空闲字节数
 * @param heap 独立堆句柄
 * @return 空闲字节数；句柄无效或在 RTOS 中断上下文中调用返回 0
 */
size_t ek_heap_get_unused(const ek_heap_t *heap);

/**
 * @brief 查询指定独立堆主池中的已用字节数
 * @param heap 独立堆句柄
 * @return 已用字节数；句柄无效或在 RTOS 中断上下文中调用返回 0
 */
size_t ek_heap_get_used(const ek_heap_t *heap);

/**
 * @brief 在单次加锁与遍历中查询指定独立堆主池的完整统计信息
 * @param heap 独立堆句柄
 * @param stat 输出统计结构体指针
 * @return 0 成功
 * @retval -ENOENT heap 无效或已销毁
 * @retval -EINVAL stat 为 NULL
 * @retval -EPERM  在 RTOS 中断上下文中调用
 */
int ek_heap_get_stat(const ek_heap_t *heap, ek_heap_stat_t *stat);

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

#        define _EK_DEFINE_HEAP_INIT(handle, fl_max, sl_log2)                                                        \
            ek_heap_t *handle;                                                                                       \
            static int _static_alloc_init_##handle(void)                                                             \
            {                                                                                                        \
                const ek_heap_cfg_t cfg = {                                                                          \
                    .max_pool_size = 0U,                                                                             \
                    .fl_index_max = (uint8_t)(fl_max),                                                               \
                    .sl_index_log2 = (uint8_t)(sl_log2),                                                             \
                };                                                                                                   \
                ek_heap_t *tmp = ek_heap_create_static_ex(handle##_mem.storage, sizeof(handle##_mem.storage), &cfg); \
                if (ek_is_err(tmp))                                                                                  \
                {                                                                                                    \
                    handle = NULL;                                                                                   \
                    return ek_ptr_err(tmp);                                                                          \
                }                                                                                                    \
                handle = tmp;                                                                                        \
                return 0;                                                                                            \
            }                                                                                                        \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_HEAP, _static_alloc_init_##handle)

/**
 * @brief 静态声明一个独立内存堆并自动注册初始化（位于默认 .bss，按 size 自动推导 FL/SL）
 * @param handle 堆句柄变量名（ek_heap_t *，跨文件可通过 extern ek_heap_t *handle; 引用）
 * @param size   堆缓冲区总字节数（编译期常量，严格占用 size 字节，含控制块开销）
 *
 * @note 必须在 .c 文件作用域使用，且同一翻译单元内重复使用 handle 会重定义。
 * @note 句柄在 ek_static_alloc_init() 执行前为 NULL，不可提前使用。
 */
#        define EK_DEFINE_HEAP(handle, size) EK_DEFINE_HEAP_EX(handle, size, 0, 0)

/**
 * @brief 静态声明一个位于指定链接器段的独立内存堆并自动注册初始化（按 size 自动推导 FL/SL）
 * @param handle  堆句柄变量名（ek_heap_t *，句柄指针位于 .bss，缓冲区位于 section）
 * @param size    堆缓冲区总字节数（编译期常量，严格占用 size 字节，含控制块开销）
 * @param section 目标链接器段名字符串字面量（如 ".tcmram"、".sdram0_data"）
 *
 * @note 目标存储区必须在 ek_static_alloc_init() 执行前已可读写（例如外部 SDRAM 须在
 *       EK_EXPORT_BOOT 阶段完成控制器初始化；若更晚才就绪，请改用 ek_heap_create_static()）。
 */
#        define EK_DEFINE_HEAP_IN(handle, size, section) EK_DEFINE_HEAP_IN_EX(handle, size, section, 0, 0)

/**
 * @brief 静态声明一个独立内存堆并显式指定该实例的 TLSF 索引参数（位于默认 .bss）
 * @param handle  堆句柄变量名（ek_heap_t *）
 * @param size    堆缓冲区总字节数（编译期常量，含控制块开销）
 * @param fl_max  TLSF FL_INDEX_MAX (10..30)，填 0 表示按 size 自动推导
 * @param sl_log2 TLSF SL_INDEX_COUNT_LOG2 (1..5)，填 0 表示按 size 自动推导
 */
#        define EK_DEFINE_HEAP_EX(handle, size, fl_max, sl_log2)                               \
            static_assert((size) > sizeof(ek_heap_t), "'size' must be larger than ek_heap_t"); \
            static union                                                                       \
            {                                                                                  \
                ek_heap_t heap; /* 把 union 对齐抬到 alignof(ek_heap_t) */                     \
                uint8_t storage[(size)];                                                       \
            } handle##_mem;                                                                    \
            _EK_DEFINE_HEAP_INIT(handle, fl_max, sl_log2)

/**
 * @brief 静态声明一个位于指定链接器段的独立内存堆并显式指定该实例的 TLSF 索引参数
 * @param handle  堆句柄变量名（ek_heap_t *，句柄指针位于 .bss，缓冲区位于 section）
 * @param size    堆缓冲区总字节数（编译期常量，严格占用 size 字节，含控制块开销）
 * @param section 目标链接器段名字符串字面量（如 ".tcmram"、".sdram0_data"）
 * @param fl_max  TLSF FL_INDEX_MAX (10..30)，填 0 表示按 size 自动推导
 * @param sl_log2 TLSF SL_INDEX_COUNT_LOG2 (1..5)，填 0 表示按 size 自动推导
 */
#        define EK_DEFINE_HEAP_IN_EX(handle, size, section, fl_max, sl_log2)                   \
            static_assert((size) > sizeof(ek_heap_t), "'size' must be larger than ek_heap_t"); \
            static union                                                                       \
            {                                                                                  \
                ek_heap_t heap; /* 把 union 对齐抬到 alignof(ek_heap_t) */                     \
                uint8_t storage[(size)];                                                       \
            } handle##_mem __EK_SECTION(section);                                              \
            _EK_DEFINE_HEAP_INIT(handle, fl_max, sl_log2)

#    endif /* EKCFG_STATIC_ALLOC == 1 */

/* ========== 内存池信息查询 ========== */

/**
 * @brief 查询指定内存池的总可用字节数
 * @param pool 内存池句柄
 * @return 内存池总字节数；在 RTOS 中断上下文中调用返回 0
 */
size_t ek_pool_total_size(pool_t pool);

/**
 * @brief 查询指定内存池中的空闲字节数
 * @param pool 内存池句柄
 * @return 空闲字节数；在 RTOS 中断上下文中调用返回 0
 */
size_t ek_pool_unused(pool_t pool);

/**
 * @brief 查询指定内存池中的已用字节数
 * @param pool 内存池句柄
 * @return 已用字节数；在 RTOS 中断上下文中调用返回 0
 */
size_t ek_pool_used(pool_t pool);

#else

/* ========================================================================
 * EKCFG_HEAP_TLSF == 0: 用户自定义内存分配器
 * 用户需要:
 *   定义 ek_malloc, ek_free, ek_realloc 函数的强版本
 * ======================================================================== */

#endif /* EKCFG_HEAP_TLSF */

#ifdef __cplusplus
}
#endif

#endif /* EK_HEAP_H */
