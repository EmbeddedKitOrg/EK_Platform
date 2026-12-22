/**
 * @file arena.h
 * @brief 线性区域分配器（Arena）
 * @author N1netyNine99
 *
 * 提供基于单向游标推进的 O(1) 变长内存分配器：
 * - 分配仅推进游标并按要求对齐，无每块元数据开销、无外部碎片
 * - 不支持逐块释放，通过 ek_arena_reset() 整块清空或 ek_arena_mark() / ek_arena_rewind() 局部回滚
 * - 面向单线程/单次事务临时内存场景（如协议解包、命令行解析），不内置锁
 */

#ifndef EK_ARENA_H
#define EK_ARENA_H

#include "ek/conf_internal.h"

#if EKCFG_ARENA == 1

#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/* ========== 类型定义 ========== */

/**
 * @brief 线性区域分配器控制块类型
 */
typedef struct ek_arena ek_arena_t;

/**
 * @brief 线性区域分配器回滚存档点类型（记录某一时刻的游标偏移）
 */
typedef size_t ek_arena_mark_t;

/**
 * @brief 线性区域分配器控制块
 */
struct ek_arena
{
    uint32_t magic; /**< 生命周期标记（有效时为固定魔数，销毁后清零） */
    size_t size; /**< 缓冲区总容量（字节） */
    size_t offset; /**< 当前已分配游标偏移（字节） */
    size_t peak; /**< 历史最高占用字节数（高水位，reset/rewind 不会清零） */
    uint8_t *buf; /**< 数据区起始地址 */
};

/* ========== 缓冲区辅助宏 ========== */

/**
 * @brief 声明一个按最大基础类型对齐的静态 arena 缓冲区
 * @param name 缓冲区变量名（uint8_t 数组，可直接配合 sizeof(name) 传给 ek_arena_create()）
 * @param size 缓冲区容量（字节）
 */
#    define EK_ARENA_STATIC_BUF(name, size) uint8_t name[(size)] __EK_ALIGNED(alignof(max_align_t))

/* ========== 生命周期与分配操作 ========== */

/**
 * @brief 在调用者提供的缓冲区上初始化线性区域分配器
 * @param arena 控制块指针
 * @param buf   数据区起始地址（推荐使用 EK_ARENA_STATIC_BUF 声明）
 * @param size  数据区容量（字节，须大于 0）
 * @return 0 成功
 * @retval -EINVAL 参数为空或 size 为 0
 *
 * @note 控制块与缓冲区均由调用者持有；ek_arena_destroy() 仅清除生命周期标记，不会释放外部内存。
 * @note 非线程安全；若跨线程或与中断共享，须由调用者自行加锁保护。
 */
int ek_arena_create(ek_arena_t *arena, void *buf, size_t size);

/**
 * @brief 销毁线性区域分配器（清除生命周期标记与控制字段，拒绝后续访问）
 * @param arena 控制块指针（传入 NULL 或已销毁句柄时直接返回）
 */
void ek_arena_destroy(ek_arena_t *arena);

/**
 * @brief 按指定对齐边界从 arena 分配内存（复杂度 O(1)）
 * @param arena 控制块指针
 * @param align 对齐字节数（必须为 2 的幂且大于 0；传 1 表示紧缩不填充）
 * @param size  要分配的字节数（须大于 0）
 * @return 成功返回满足对齐要求的内存指针，空间不足、参数非法或句柄无效返回 NULL
 */
void *ek_arena_alloc_aligned(ek_arena_t *arena, size_t align, size_t size);

/**
 * @brief 从 arena 分配按 alignof(max_align_t) 对齐的内存（复杂度 O(1)）
 * @param arena 控制块指针
 * @param size  要分配的字节数（须大于 0）
 * @return 成功返回对齐的内存指针，空间不足或句柄无效返回 NULL
 *
 * @note 等价于 ek_arena_alloc_aligned(arena, alignof(max_align_t), size)，可安全存放任意 C 基础类型与结构体。
 */
void *ek_arena_alloc(ek_arena_t *arena, size_t size);

/**
 * @brief 从 arena 分配并清零数组内存（按 alignof(max_align_t) 对齐）
 * @param arena 控制块指针
 * @param nmemb 元素个数（须大于 0）
 * @param size  单个元素字节数（须大于 0）
 * @return 成功返回已清零的内存指针，空间不足、乘积溢出或句柄无效返回 NULL
 */
void *ek_arena_calloc(ek_arena_t *arena, size_t nmemb, size_t size);

/* ========== 批量回收与局部回滚 ========== */

/**
 * @brief 重置游标至起点，一次性回收 arena 中全部已分配内存（复杂度 O(1)）
 * @param arena 控制块指针
 *
 * @note 不会清零缓冲区旧数据，也不会清零历史峰值 peak。
 */
void ek_arena_reset(ek_arena_t *arena);

/**
 * @brief 记录当前游标位置作为回滚存档点
 * @param arena 控制块指针
 * @return 当前游标偏移；句柄无效或已销毁返回 0
 *
 * @note 配合 ek_arena_rewind() 实现嵌套作用域内的临时内存一键回收。
 */
ek_arena_mark_t ek_arena_mark(const ek_arena_t *arena);

/**
 * @brief 将游标回退到之前记录的存档点（复杂度 O(1)）
 * @param arena 控制块指针
 * @param mark  由 ek_arena_mark() 获取的存档点（若 mark > 当前 offset 则安全忽略）
 */
void ek_arena_rewind(ek_arena_t *arena, ek_arena_mark_t mark);

/* ========== 状态查询 ========== */

/**
 * @brief 查询 arena 总容量（字节）
 * @param arena 控制块指针
 * @return 总字节数；句柄无效或已销毁返回 0
 */
size_t ek_arena_total(const ek_arena_t *arena);

/**
 * @brief 查询 arena 当前已用字节数（含对齐填充）
 * @param arena 控制块指针
 * @return 已用字节数；句柄无效或已销毁返回 0
 */
size_t ek_arena_used(const ek_arena_t *arena);

/**
 * @brief 查询 arena 当前剩余字节数
 * @param arena 控制块指针
 * @return 剩余字节数；句柄无效或已销毁返回 0
 */
size_t ek_arena_unused(const ek_arena_t *arena);

/**
 * @brief 查询 arena 历史最高占用字节数（高水位）
 * @param arena 控制块指针
 * @return 历史峰值字节数；句柄无效或已销毁返回 0
 */
size_t ek_arena_peak(const ek_arena_t *arena);

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_ARENA == 1 */

#endif /* EK_ARENA_H */
