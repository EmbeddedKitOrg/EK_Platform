/**
 * @file atomic.h
 * @brief 跨架构纯头文件原子操作原语
 * @author N1netyNine99
 *
 * 提供面向嵌入式与宿主平台的无锁/临界区自适应原子操作：
 * - 支持原生硬件无锁原子的平台（Cortex-M3/M4/M7/M23/M33/M55、RISC-V A 扩展、Host x86_64）：
 *   直接映射为编译器 __atomic_* 内建指令，零额外库依赖（不依赖 libatomic），兼容 C 与 C++。
 * - 无硬件 RMW 指令的单核 MCU（如 Cortex-M0、无 A 扩展 RISC-V、ARMCC 5）：
 *   对齐读写使用硬件单指令 + 屏障，RMW 操作自动回退至 ek_arch_irq_lock() / ek_arch_irq_unlock()。
 * - 使用强类型结构体封装（ek_atomic_i32_t / ek_atomic_u32_t / ek_atomic_size_t /
 *   ek_atomic_ptr_t / ek_atomic_bool_t），在编译期阻止非原子直接读写。
 * - 同时提供显式类型函数（ek_atomic_u32_load 等）与泛型接口（C11 _Generic / C++ 重载）。
 *
 * @note 32 位 MCU 上不提供 64 位无锁原子类型，避免隐式引入 libatomic 链接依赖。
 */

#ifndef EK_ATOMIC_H
#define EK_ATOMIC_H

#include "ek/core/def.h"

/* ========== 硬件无锁能力判定 ========== */
#if defined(__ATOMIC_RELAXED) && defined(__GCC_ATOMIC_BOOL_LOCK_FREE) && (__GCC_ATOMIC_BOOL_LOCK_FREE == 2)
#    define _EK_ATOMIC_HW_BOOL 1
#else
#    define _EK_ATOMIC_HW_BOOL 0
#endif

#if defined(__ATOMIC_RELAXED) && defined(__GCC_ATOMIC_INT_LOCK_FREE) && (__GCC_ATOMIC_INT_LOCK_FREE == 2)
#    define _EK_ATOMIC_HW_32 1
#else
#    define _EK_ATOMIC_HW_32 0
#endif

#if defined(__ATOMIC_RELAXED) && defined(__GCC_ATOMIC_POINTER_LOCK_FREE) && (__GCC_ATOMIC_POINTER_LOCK_FREE == 2)
#    define _EK_ATOMIC_HW_PTR 1
#else
#    define _EK_ATOMIC_HW_PTR 0
#endif

#if (!_EK_ATOMIC_HW_BOOL) || (!_EK_ATOMIC_HW_32) || (!_EK_ATOMIC_HW_PTR)
#    define _EK_ATOMIC_NEED_IRQ_FALLBACK 1
#    include "ek/core/arch.h"
#    if EKCFG_ARCH != 1
#        error "ek/core/atomic.h: target lacks lock-free atomics and requires EKCFG_ARCH == 1 for IRQ fallback"
#    endif
#else
#    define _EK_ATOMIC_NEED_IRQ_FALLBACK 0
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* ========== 内存序枚举 ========== */

/**
 * @brief 原子操作内存序
 */
#if defined(__ATOMIC_RELAXED)
typedef enum
{
    EK_ATOMIC_RELAXED = __ATOMIC_RELAXED, /**< 仅保证操作本身原子性，不施加跨变量顺序约束 */
    EK_ATOMIC_ACQUIRE = __ATOMIC_ACQUIRE, /**< 获取语义：防止后续读写重排到此操作之前 */
    EK_ATOMIC_RELEASE = __ATOMIC_RELEASE, /**< 释放语义：防止先前读写重排到此操作之后 */
    EK_ATOMIC_ACQ_REL = __ATOMIC_ACQ_REL, /**< 同时具备获取与释放语义（用于 RMW 操作） */
    EK_ATOMIC_SEQ_CST = __ATOMIC_SEQ_CST, /**< 顺序一致性（最强约束，默认内存序） */
} ek_atomic_order_t;
#else
typedef enum
{
    EK_ATOMIC_RELAXED = 0, /**< 仅保证操作本身原子性，不施加跨变量顺序约束 */
    EK_ATOMIC_ACQUIRE = 2, /**< 获取语义：防止后续读写重排到此操作之前 */
    EK_ATOMIC_RELEASE = 3, /**< 释放语义：防止先前读写重排到此操作之后 */
    EK_ATOMIC_ACQ_REL = 4, /**< 同时具备获取与释放语义（用于 RMW 操作） */
    EK_ATOMIC_SEQ_CST = 5, /**< 顺序一致性（最强约束，默认内存序） */
} ek_atomic_order_t;
#endif

/* ========== 强类型原子对象 ========== */

/** @brief 32 位有符号原子整数 */
typedef struct
{
    volatile int32_t v;
} __EK_ALIGNED(4) ek_atomic_i32_t;

/** @brief 32 位无符号原子整数 */
typedef struct
{
    volatile uint32_t v;
} __EK_ALIGNED(4) ek_atomic_u32_t;

/** @brief 字长无符号原子整数（与 size_t 等宽） */
typedef struct
{
    volatile size_t v;
} __EK_ALIGNED(sizeof(size_t)) ek_atomic_size_t;

/** @brief 原子通用指针 */
typedef struct
{
    void *volatile v;
} __EK_ALIGNED(sizeof(void *)) ek_atomic_ptr_t;

/** @brief 原子布尔量 */
typedef struct
{
    volatile uint8_t v;
} ek_atomic_bool_t;

EK_STATIC_ASSERT(sizeof(ek_atomic_i32_t) == sizeof(int32_t), "ek_atomic_i32_t size mismatch");
EK_STATIC_ASSERT(sizeof(ek_atomic_u32_t) == sizeof(uint32_t), "ek_atomic_u32_t size mismatch");
EK_STATIC_ASSERT(sizeof(ek_atomic_size_t) == sizeof(size_t), "ek_atomic_size_t size mismatch");
EK_STATIC_ASSERT(sizeof(ek_atomic_ptr_t) == sizeof(void *), "ek_atomic_ptr_t size mismatch");
EK_STATIC_ASSERT(sizeof(ek_atomic_bool_t) == sizeof(uint8_t), "ek_atomic_bool_t size mismatch");

/**
 * @brief 原子变量静态初始化宏
 * @param val 初始值
 */
#define EK_ATOMIC_INIT(val) { (val) }

/* ========== 屏障原语 ========== */

/**
 * @brief 纯编译器内存屏障（不生成 CPU 屏障指令）
 * @note 阻止编译器跨屏障重排内存读写，常用于单核上下文与 ISR 同步。
 */
static inline void ek_atomic_compiler_barrier(void)
{
    __EK_ASM("" :: : "memory");
}

/**
 * @brief 信号/中断级内存屏障（仅约束同一执行流内的编译器重排）
 * @param order 内存序
 */
static inline void ek_atomic_signal_fence(ek_atomic_order_t order)
{
#if defined(__ATOMIC_RELAXED)
    __atomic_signal_fence((int)order);
#else
    if (order != EK_ATOMIC_RELAXED)
    {
        ek_atomic_compiler_barrier();
    }
#endif
}

/**
 * @brief 线程/硬件级内存屏障（约束 CPU 与编译器重排）
 * @param order 内存序
 */
static inline void ek_atomic_thread_fence(ek_atomic_order_t order)
{
#if defined(__ATOMIC_RELAXED)
    __atomic_thread_fence((int)order);
#else
    if (order != EK_ATOMIC_RELAXED)
    {
        ek_arch_dmb();
    }
#endif
}

/* ========== 整型原子操作生成宏（内部实现） ========== */

#define _EK_ATOMIC_DEFINE_INT_COMMON(tag, type, obj_t)                                                            \
    static inline void ek_atomic_##tag##_init(obj_t *obj, type val)                                               \
    {                                                                                                             \
        obj->v = val;                                                                                             \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_load(const obj_t *obj)                                                   \
    {                                                                                                             \
        return ek_atomic_##tag##_load_explicit(obj, EK_ATOMIC_SEQ_CST);                                           \
    }                                                                                                             \
    static inline void ek_atomic_##tag##_store(obj_t *obj, type val)                                              \
    {                                                                                                             \
        ek_atomic_##tag##_store_explicit(obj, val, EK_ATOMIC_SEQ_CST);                                            \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_xchg(obj_t *obj, type val)                                               \
    {                                                                                                             \
        return ek_atomic_##tag##_xchg_explicit(obj, val, EK_ATOMIC_SEQ_CST);                                      \
    }                                                                                                             \
    static inline bool ek_atomic_##tag##_cas(obj_t *obj, type *expected, type desired)                            \
    {                                                                                                             \
        return ek_atomic_##tag##_cas_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST);      \
    }                                                                                                             \
    static inline bool ek_atomic_##tag##_cas_weak(obj_t *obj, type *expected, type desired)                       \
    {                                                                                                             \
        return ek_atomic_##tag##_cas_weak_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST); \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_fetch_add(obj_t *obj, type arg)                                          \
    {                                                                                                             \
        return ek_atomic_##tag##_fetch_add_explicit(obj, arg, EK_ATOMIC_SEQ_CST);                                 \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_fetch_sub(obj_t *obj, type arg)                                          \
    {                                                                                                             \
        return ek_atomic_##tag##_fetch_sub_explicit(obj, arg, EK_ATOMIC_SEQ_CST);                                 \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_fetch_and(obj_t *obj, type arg)                                          \
    {                                                                                                             \
        return ek_atomic_##tag##_fetch_and_explicit(obj, arg, EK_ATOMIC_SEQ_CST);                                 \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_fetch_or(obj_t *obj, type arg)                                           \
    {                                                                                                             \
        return ek_atomic_##tag##_fetch_or_explicit(obj, arg, EK_ATOMIC_SEQ_CST);                                  \
    }                                                                                                             \
    static inline type ek_atomic_##tag##_fetch_xor(obj_t *obj, type arg)                                          \
    {                                                                                                             \
        return ek_atomic_##tag##_fetch_xor_explicit(obj, arg, EK_ATOMIC_SEQ_CST);                                 \
    }

#define _EK_ATOMIC_DEFINE_INT_HW(tag, type, obj_t)                                                         \
    static inline type ek_atomic_##tag##_load_explicit(const obj_t *obj, ek_atomic_order_t order)          \
    {                                                                                                      \
        return __atomic_load_n(&obj->v, (int)order);                                                       \
    }                                                                                                      \
    static inline void ek_atomic_##tag##_store_explicit(obj_t *obj, type val, ek_atomic_order_t order)     \
    {                                                                                                      \
        __atomic_store_n(&obj->v, val, (int)order);                                                        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_xchg_explicit(obj_t *obj, type val, ek_atomic_order_t order)      \
    {                                                                                                      \
        return __atomic_exchange_n(&obj->v, val, (int)order);                                              \
    }                                                                                                      \
    static inline bool ek_atomic_##tag##_cas_explicit(                                                     \
        obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail)          \
    {                                                                                                      \
        return __atomic_compare_exchange_n(&obj->v, expected, desired, false, (int)succ, (int)fail);       \
    }                                                                                                      \
    static inline bool ek_atomic_##tag##_cas_weak_explicit(                                                \
        obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail)          \
    {                                                                                                      \
        return __atomic_compare_exchange_n(&obj->v, expected, desired, true, (int)succ, (int)fail);        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_add_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        return __atomic_fetch_add(&obj->v, arg, (int)order);                                               \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_sub_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        return __atomic_fetch_sub(&obj->v, arg, (int)order);                                               \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_and_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        return __atomic_fetch_and(&obj->v, arg, (int)order);                                               \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_or_explicit(obj_t *obj, type arg, ek_atomic_order_t order)  \
    {                                                                                                      \
        return __atomic_fetch_or(&obj->v, arg, (int)order);                                                \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_xor_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        return __atomic_fetch_xor(&obj->v, arg, (int)order);                                               \
    }                                                                                                      \
    _EK_ATOMIC_DEFINE_INT_COMMON(tag, type, obj_t)

#define _EK_ATOMIC_DEFINE_INT_SW(tag, type, obj_t)                                                         \
    static inline type ek_atomic_##tag##_load_explicit(const obj_t *obj, ek_atomic_order_t order)          \
    {                                                                                                      \
        if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);                         \
        type val = obj->v;                                                                                 \
        if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_ACQUIRE);                         \
        return val;                                                                                        \
    }                                                                                                      \
    static inline void ek_atomic_##tag##_store_explicit(obj_t *obj, type val, ek_atomic_order_t order)     \
    {                                                                                                      \
        if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_RELEASE);                         \
        obj->v = val;                                                                                      \
        if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);                         \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_xchg_explicit(obj_t *obj, type val, ek_atomic_order_t order)      \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = val;                                                                                      \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    static inline bool ek_atomic_##tag##_cas_explicit(                                                     \
        obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail)          \
    {                                                                                                      \
        __EK_UNUSED(succ);                                                                                 \
        __EK_UNUSED(fail);                                                                                 \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type cur = obj->v;                                                                                 \
        bool ok = (cur == *expected);                                                                      \
        if (ok)                                                                                            \
        {                                                                                                  \
            obj->v = desired;                                                                              \
        }                                                                                                  \
        else                                                                                               \
        {                                                                                                  \
            *expected = cur;                                                                               \
        }                                                                                                  \
        ek_arch_irq_unlock(flags);                                                                         \
        return ok;                                                                                         \
    }                                                                                                      \
    static inline bool ek_atomic_##tag##_cas_weak_explicit(                                                \
        obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail)          \
    {                                                                                                      \
        return ek_atomic_##tag##_cas_explicit(obj, expected, desired, succ, fail);                         \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_add_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = (type)(old + arg);                                                                        \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_sub_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = (type)(old - arg);                                                                        \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_and_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = (type)(old & arg);                                                                        \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_or_explicit(obj_t *obj, type arg, ek_atomic_order_t order)  \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = (type)(old | arg);                                                                        \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    static inline type ek_atomic_##tag##_fetch_xor_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
    {                                                                                                      \
        __EK_UNUSED(order);                                                                                \
        uint32_t flags = ek_arch_irq_lock();                                                               \
        type old = obj->v;                                                                                 \
        obj->v = (type)(old ^ arg);                                                                        \
        ek_arch_irq_unlock(flags);                                                                         \
        return old;                                                                                        \
    }                                                                                                      \
    _EK_ATOMIC_DEFINE_INT_COMMON(tag, type, obj_t)

/* ========== 整型原子操作实例化：i32 / u32 / size ========== */

#if _EK_ATOMIC_HW_32
_EK_ATOMIC_DEFINE_INT_HW(i32, int32_t, ek_atomic_i32_t)
_EK_ATOMIC_DEFINE_INT_HW(u32, uint32_t, ek_atomic_u32_t)
#else
_EK_ATOMIC_DEFINE_INT_SW(i32, int32_t, ek_atomic_i32_t)
_EK_ATOMIC_DEFINE_INT_SW(u32, uint32_t, ek_atomic_u32_t)
#endif

#if _EK_ATOMIC_HW_PTR
_EK_ATOMIC_DEFINE_INT_HW(size, size_t, ek_atomic_size_t)
#else
_EK_ATOMIC_DEFINE_INT_SW(size, size_t, ek_atomic_size_t)
#endif

#undef _EK_ATOMIC_DEFINE_INT_COMMON
#undef _EK_ATOMIC_DEFINE_INT_HW
#undef _EK_ATOMIC_DEFINE_INT_SW

/* ========== 指针原子操作：ptr ========== */

static inline void ek_atomic_ptr_init(ek_atomic_ptr_t *obj, void *val)
{
    obj->v = val;
}

static inline void *ek_atomic_ptr_load_explicit(const ek_atomic_ptr_t *obj, ek_atomic_order_t order)
{
#if _EK_ATOMIC_HW_PTR
    return __atomic_load_n(&obj->v, (int)order);
#else
    if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);
    void *val = obj->v;
    if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_ACQUIRE);
    return val;
#endif
}

static inline void ek_atomic_ptr_store_explicit(ek_atomic_ptr_t *obj, void *val, ek_atomic_order_t order)
{
#if _EK_ATOMIC_HW_PTR
    __atomic_store_n(&obj->v, val, (int)order);
#else
    if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_RELEASE);
    obj->v = val;
    if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);
#endif
}

static inline void *ek_atomic_ptr_xchg_explicit(ek_atomic_ptr_t *obj, void *val, ek_atomic_order_t order)
{
#if _EK_ATOMIC_HW_PTR
    return __atomic_exchange_n(&obj->v, val, (int)order);
#else
    __EK_UNUSED(order);
    uint32_t flags = ek_arch_irq_lock();
    void *old = obj->v;
    obj->v = val;
    ek_arch_irq_unlock(flags);
    return old;
#endif
}

static inline bool ek_atomic_ptr_cas_explicit(
    ek_atomic_ptr_t *obj, void **expected, void *desired, ek_atomic_order_t succ, ek_atomic_order_t fail)
{
#if _EK_ATOMIC_HW_PTR
    return __atomic_compare_exchange_n(&obj->v, expected, desired, false, (int)succ, (int)fail);
#else
    __EK_UNUSED(succ);
    __EK_UNUSED(fail);
    uint32_t flags = ek_arch_irq_lock();
    void *cur = obj->v;
    bool ok = (cur == *expected);
    if (ok)
    {
        obj->v = desired;
    }
    else
    {
        *expected = cur;
    }
    ek_arch_irq_unlock(flags);
    return ok;
#endif
}

static inline bool ek_atomic_ptr_cas_weak_explicit(
    ek_atomic_ptr_t *obj, void **expected, void *desired, ek_atomic_order_t succ, ek_atomic_order_t fail)
{
#if _EK_ATOMIC_HW_PTR
    return __atomic_compare_exchange_n(&obj->v, expected, desired, true, (int)succ, (int)fail);
#else
    return ek_atomic_ptr_cas_explicit(obj, expected, desired, succ, fail);
#endif
}

static inline void *ek_atomic_ptr_load(const ek_atomic_ptr_t *obj)
{
    return ek_atomic_ptr_load_explicit(obj, EK_ATOMIC_SEQ_CST);
}

static inline void ek_atomic_ptr_store(ek_atomic_ptr_t *obj, void *val)
{
    ek_atomic_ptr_store_explicit(obj, val, EK_ATOMIC_SEQ_CST);
}

static inline void *ek_atomic_ptr_xchg(ek_atomic_ptr_t *obj, void *val)
{
    return ek_atomic_ptr_xchg_explicit(obj, val, EK_ATOMIC_SEQ_CST);
}

static inline bool ek_atomic_ptr_cas(ek_atomic_ptr_t *obj, void **expected, void *desired)
{
    return ek_atomic_ptr_cas_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST);
}

static inline bool ek_atomic_ptr_cas_weak(ek_atomic_ptr_t *obj, void **expected, void *desired)
{
    return ek_atomic_ptr_cas_weak_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST);
}

/* ========== 布尔原子操作：bool ========== */

static inline void ek_atomic_bool_init(ek_atomic_bool_t *obj, bool val)
{
    obj->v = val ? 1U : 0U;
}

static inline bool ek_atomic_bool_load_explicit(const ek_atomic_bool_t *obj, ek_atomic_order_t order)
{
#if _EK_ATOMIC_HW_BOOL
    return __atomic_load_n(&obj->v, (int)order) != 0U;
#else
    if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);
    uint8_t val = obj->v;
    if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_ACQUIRE);
    return val != 0U;
#endif
}

static inline void ek_atomic_bool_store_explicit(ek_atomic_bool_t *obj, bool val, ek_atomic_order_t order)
{
    uint8_t norm = val ? 1U : 0U;
#if _EK_ATOMIC_HW_BOOL
    __atomic_store_n(&obj->v, norm, (int)order);
#else
    if (order != EK_ATOMIC_RELAXED) ek_atomic_thread_fence(EK_ATOMIC_RELEASE);
    obj->v = norm;
    if (order == EK_ATOMIC_SEQ_CST) ek_atomic_thread_fence(EK_ATOMIC_SEQ_CST);
#endif
}

static inline bool ek_atomic_bool_xchg_explicit(ek_atomic_bool_t *obj, bool val, ek_atomic_order_t order)
{
    uint8_t norm = val ? 1U : 0U;
#if _EK_ATOMIC_HW_BOOL
    return __atomic_exchange_n(&obj->v, norm, (int)order) != 0U;
#else
    __EK_UNUSED(order);
    uint32_t flags = ek_arch_irq_lock();
    uint8_t old = obj->v;
    obj->v = norm;
    ek_arch_irq_unlock(flags);
    return old != 0U;
#endif
}

static inline bool ek_atomic_bool_cas_explicit(
    ek_atomic_bool_t *obj, bool *expected, bool desired, ek_atomic_order_t succ, ek_atomic_order_t fail)
{
    uint8_t exp = *expected ? 1U : 0U;
    uint8_t des = desired ? 1U : 0U;
#if _EK_ATOMIC_HW_BOOL
    bool ok = __atomic_compare_exchange_n(&obj->v, &exp, des, false, (int)succ, (int)fail);
    *expected = (exp != 0U);
    return ok;
#else
    __EK_UNUSED(succ);
    __EK_UNUSED(fail);
    uint32_t flags = ek_arch_irq_lock();
    uint8_t cur = obj->v ? 1U : 0U;
    bool ok = (cur == exp);
    if (ok)
    {
        obj->v = des;
    }
    else
    {
        *expected = (cur != 0U);
    }
    ek_arch_irq_unlock(flags);
    return ok;
#endif
}

static inline bool ek_atomic_bool_cas_weak_explicit(
    ek_atomic_bool_t *obj, bool *expected, bool desired, ek_atomic_order_t succ, ek_atomic_order_t fail)
{
#if _EK_ATOMIC_HW_BOOL
    uint8_t exp = *expected ? 1U : 0U;
    uint8_t des = desired ? 1U : 0U;
    bool ok = __atomic_compare_exchange_n(&obj->v, &exp, des, true, (int)succ, (int)fail);
    *expected = (exp != 0U);
    return ok;
#else
    return ek_atomic_bool_cas_explicit(obj, expected, desired, succ, fail);
#endif
}

static inline bool ek_atomic_bool_load(const ek_atomic_bool_t *obj)
{
    return ek_atomic_bool_load_explicit(obj, EK_ATOMIC_SEQ_CST);
}

static inline void ek_atomic_bool_store(ek_atomic_bool_t *obj, bool val)
{
    ek_atomic_bool_store_explicit(obj, val, EK_ATOMIC_SEQ_CST);
}

static inline bool ek_atomic_bool_xchg(ek_atomic_bool_t *obj, bool val)
{
    return ek_atomic_bool_xchg_explicit(obj, val, EK_ATOMIC_SEQ_CST);
}

static inline bool ek_atomic_bool_cas(ek_atomic_bool_t *obj, bool *expected, bool desired)
{
    return ek_atomic_bool_cas_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST);
}

static inline bool ek_atomic_bool_cas_weak(ek_atomic_bool_t *obj, bool *expected, bool desired)
{
    return ek_atomic_bool_cas_weak_explicit(obj, expected, desired, EK_ATOMIC_SEQ_CST, EK_ATOMIC_SEQ_CST);
}

#ifdef __cplusplus
} /* extern "C" */
#endif

/* ========== 泛型分发封装（C11 _Generic / C++ 函数重载） ========== */

#if defined(__cplusplus)

#    define _EK_ATOMIC_CXX_COMMON_OVERLOADS(tag, type, obj_t)                                         \
        static inline void ek_atomic_init(obj_t *obj, type val)                                       \
        {                                                                                             \
            ek_atomic_##tag##_init(obj, val);                                                         \
        }                                                                                             \
        static inline type ek_atomic_load_explicit(const obj_t *obj, ek_atomic_order_t order)         \
        {                                                                                             \
            return ek_atomic_##tag##_load_explicit(obj, order);                                       \
        }                                                                                             \
        static inline type ek_atomic_load(const obj_t *obj)                                           \
        {                                                                                             \
            return ek_atomic_##tag##_load(obj);                                                       \
        }                                                                                             \
        static inline void ek_atomic_store_explicit(obj_t *obj, type val, ek_atomic_order_t order)    \
        {                                                                                             \
            ek_atomic_##tag##_store_explicit(obj, val, order);                                        \
        }                                                                                             \
        static inline void ek_atomic_store(obj_t *obj, type val)                                      \
        {                                                                                             \
            ek_atomic_##tag##_store(obj, val);                                                        \
        }                                                                                             \
        static inline type ek_atomic_xchg_explicit(obj_t *obj, type val, ek_atomic_order_t order)     \
        {                                                                                             \
            return ek_atomic_##tag##_xchg_explicit(obj, val, order);                                  \
        }                                                                                             \
        static inline type ek_atomic_xchg(obj_t *obj, type val)                                       \
        {                                                                                             \
            return ek_atomic_##tag##_xchg(obj, val);                                                  \
        }                                                                                             \
        static inline bool ek_atomic_cas_explicit(                                                    \
            obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail) \
        {                                                                                             \
            return ek_atomic_##tag##_cas_explicit(obj, expected, desired, succ, fail);                \
        }                                                                                             \
        static inline bool ek_atomic_cas(obj_t *obj, type *expected, type desired)                    \
        {                                                                                             \
            return ek_atomic_##tag##_cas(obj, expected, desired);                                     \
        }                                                                                             \
        static inline bool ek_atomic_cas_weak_explicit(                                               \
            obj_t *obj, type *expected, type desired, ek_atomic_order_t succ, ek_atomic_order_t fail) \
        {                                                                                             \
            return ek_atomic_##tag##_cas_weak_explicit(obj, expected, desired, succ, fail);           \
        }                                                                                             \
        static inline bool ek_atomic_cas_weak(obj_t *obj, type *expected, type desired)               \
        {                                                                                             \
            return ek_atomic_##tag##_cas_weak(obj, expected, desired);                                \
        }

#    define _EK_ATOMIC_CXX_INT_OVERLOADS(tag, type, obj_t)                                             \
        _EK_ATOMIC_CXX_COMMON_OVERLOADS(tag, type, obj_t)                                              \
        static inline type ek_atomic_fetch_add_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_add_explicit(obj, arg, order);                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_add(obj_t *obj, type arg)                                   \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_add(obj, arg);                                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_sub_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_sub_explicit(obj, arg, order);                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_sub(obj_t *obj, type arg)                                   \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_sub(obj, arg);                                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_and_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_and_explicit(obj, arg, order);                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_and(obj_t *obj, type arg)                                   \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_and(obj, arg);                                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_or_explicit(obj_t *obj, type arg, ek_atomic_order_t order)  \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_or_explicit(obj, arg, order);                               \
        }                                                                                              \
        static inline type ek_atomic_fetch_or(obj_t *obj, type arg)                                    \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_or(obj, arg);                                               \
        }                                                                                              \
        static inline type ek_atomic_fetch_xor_explicit(obj_t *obj, type arg, ek_atomic_order_t order) \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_xor_explicit(obj, arg, order);                              \
        }                                                                                              \
        static inline type ek_atomic_fetch_xor(obj_t *obj, type arg)                                   \
        {                                                                                              \
            return ek_atomic_##tag##_fetch_xor(obj, arg);                                              \
        }

_EK_ATOMIC_CXX_INT_OVERLOADS(i32, int32_t, ek_atomic_i32_t)
_EK_ATOMIC_CXX_INT_OVERLOADS(u32, uint32_t, ek_atomic_u32_t)
_EK_ATOMIC_CXX_INT_OVERLOADS(size, size_t, ek_atomic_size_t)
_EK_ATOMIC_CXX_COMMON_OVERLOADS(ptr, void *, ek_atomic_ptr_t)
_EK_ATOMIC_CXX_COMMON_OVERLOADS(bool, bool, ek_atomic_bool_t)

#    undef _EK_ATOMIC_CXX_COMMON_OVERLOADS
#    undef _EK_ATOMIC_CXX_INT_OVERLOADS

#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)

#    define _EK_ATOMIC_DISPATCH_ALL_CONST(obj, op)         \
        _Generic((obj),                                    \
            ek_atomic_i32_t *: ek_atomic_i32_##op,         \
            const ek_atomic_i32_t *: ek_atomic_i32_##op,   \
            ek_atomic_u32_t *: ek_atomic_u32_##op,         \
            const ek_atomic_u32_t *: ek_atomic_u32_##op,   \
            ek_atomic_size_t *: ek_atomic_size_##op,       \
            const ek_atomic_size_t *: ek_atomic_size_##op, \
            ek_atomic_ptr_t *: ek_atomic_ptr_##op,         \
            const ek_atomic_ptr_t *: ek_atomic_ptr_##op,   \
            ek_atomic_bool_t *: ek_atomic_bool_##op,       \
            const ek_atomic_bool_t *: ek_atomic_bool_##op)

#    define _EK_ATOMIC_DISPATCH_ALL(obj, op)         \
        _Generic((obj),                              \
            ek_atomic_i32_t *: ek_atomic_i32_##op,   \
            ek_atomic_u32_t *: ek_atomic_u32_##op,   \
            ek_atomic_size_t *: ek_atomic_size_##op, \
            ek_atomic_ptr_t *: ek_atomic_ptr_##op,   \
            ek_atomic_bool_t *: ek_atomic_bool_##op)

#    define _EK_ATOMIC_DISPATCH_INT(obj, op)       \
        _Generic((obj),                            \
            ek_atomic_i32_t *: ek_atomic_i32_##op, \
            ek_atomic_u32_t *: ek_atomic_u32_##op, \
            ek_atomic_size_t *: ek_atomic_size_##op)

/** @brief 非原子初始化任意受支持的原子对象 */
#    define ek_atomic_init(obj, val)            _EK_ATOMIC_DISPATCH_ALL((obj), init)((obj), (val))

/** @brief 按指定内存序原子读取 */
#    define ek_atomic_load_explicit(obj, order) _EK_ATOMIC_DISPATCH_ALL_CONST((obj), load_explicit)((obj), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 原子读取 */
#    define ek_atomic_load(obj)                 _EK_ATOMIC_DISPATCH_ALL_CONST((obj), load)(obj)

/** @brief 按指定内存序原子写入 */
#    define ek_atomic_store_explicit(obj, val, order) \
        _EK_ATOMIC_DISPATCH_ALL((obj), store_explicit)((obj), (val), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 原子写入 */
#    define ek_atomic_store(obj, val) _EK_ATOMIC_DISPATCH_ALL((obj), store)((obj), (val))

/** @brief 按指定内存序原子交换，返回旧值 */
#    define ek_atomic_xchg_explicit(obj, val, order) \
        _EK_ATOMIC_DISPATCH_ALL((obj), xchg_explicit)((obj), (val), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 原子交换，返回旧值 */
#    define ek_atomic_xchg(obj, val) _EK_ATOMIC_DISPATCH_ALL((obj), xchg)((obj), (val))

/** @brief 按指定内存序执行强比较交换（CAS） */
#    define ek_atomic_cas_explicit(obj, expected, desired, succ, fail) \
        _EK_ATOMIC_DISPATCH_ALL((obj), cas_explicit)((obj), (expected), (desired), (succ), (fail))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行强比较交换（CAS） */
#    define ek_atomic_cas(obj, expected, desired) _EK_ATOMIC_DISPATCH_ALL((obj), cas)((obj), (expected), (desired))

/** @brief 按指定内存序执行弱比较交换（允许伪失败，适合循环内使用） */
#    define ek_atomic_cas_weak_explicit(obj, expected, desired, succ, fail) \
        _EK_ATOMIC_DISPATCH_ALL((obj), cas_weak_explicit)((obj), (expected), (desired), (succ), (fail))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行弱比较交换 */
#    define ek_atomic_cas_weak(obj, expected, desired) \
        _EK_ATOMIC_DISPATCH_ALL((obj), cas_weak)((obj), (expected), (desired))

/** @brief 按指定内存序执行原子加，返回修改前旧值 */
#    define ek_atomic_fetch_add_explicit(obj, arg, order) \
        _EK_ATOMIC_DISPATCH_INT((obj), fetch_add_explicit)((obj), (arg), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行原子加，返回修改前旧值 */
#    define ek_atomic_fetch_add(obj, arg) _EK_ATOMIC_DISPATCH_INT((obj), fetch_add)((obj), (arg))

/** @brief 按指定内存序执行原子减，返回修改前旧值 */
#    define ek_atomic_fetch_sub_explicit(obj, arg, order) \
        _EK_ATOMIC_DISPATCH_INT((obj), fetch_sub_explicit)((obj), (arg), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行原子减，返回修改前旧值 */
#    define ek_atomic_fetch_sub(obj, arg) _EK_ATOMIC_DISPATCH_INT((obj), fetch_sub)((obj), (arg))

/** @brief 按指定内存序执行原子按位与，返回修改前旧值 */
#    define ek_atomic_fetch_and_explicit(obj, arg, order) \
        _EK_ATOMIC_DISPATCH_INT((obj), fetch_and_explicit)((obj), (arg), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行原子按位与，返回修改前旧值 */
#    define ek_atomic_fetch_and(obj, arg) _EK_ATOMIC_DISPATCH_INT((obj), fetch_and)((obj), (arg))

/** @brief 按指定内存序执行原子按位或，返回修改前旧值 */
#    define ek_atomic_fetch_or_explicit(obj, arg, order) \
        _EK_ATOMIC_DISPATCH_INT((obj), fetch_or_explicit)((obj), (arg), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行原子按位或，返回修改前旧值 */
#    define ek_atomic_fetch_or(obj, arg) _EK_ATOMIC_DISPATCH_INT((obj), fetch_or)((obj), (arg))

/** @brief 按指定内存序执行原子按位异或，返回修改前旧值 */
#    define ek_atomic_fetch_xor_explicit(obj, arg, order) \
        _EK_ATOMIC_DISPATCH_INT((obj), fetch_xor_explicit)((obj), (arg), (order))

/** @brief 按 EK_ATOMIC_SEQ_CST 执行原子按位异或，返回修改前旧值 */
#    define ek_atomic_fetch_xor(obj, arg) _EK_ATOMIC_DISPATCH_INT((obj), fetch_xor)((obj), (arg))

#endif /* __cplusplus / C11 */

#endif /* EK_ATOMIC_H */
