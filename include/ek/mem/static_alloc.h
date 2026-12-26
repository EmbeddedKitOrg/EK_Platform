/**
 * @file static_alloc.h
 * @brief 静态对象自动注册与初始化
 * @author N1netyNine99
 *
 * 将 EK_DEFINE_* 展开出的对象登记到 .ek_static_alloc 链接器段，
 * 由 ek_static_alloc_init() 按 order 升序批量初始化。
 *
 * @note 使用前需在链接脚本 (.ld) 中添加以下段定义：
 * @code
 * .ek_static_alloc :
 * {
 *     . = ALIGN(4);
 *     _ek_static_alloc_start = .;
 *     KEEP(*(SORT(.ek_static_alloc*)))
 *     . = ALIGN(4);
 *     _ek_static_alloc_end = .;
 * } > FLASH
 * @endcode
 *
 * @note EKCFG_EXPORT == 1 时，ek_static_alloc_init() 会通过
 *       EK_EXPORT_CORE 在 ek_export_init() 中自动调用。
 *       未启用 ek_export 时，必须在堆初始化之后手动调用
 *       ek_static_alloc_init()。
 */

#ifndef EK_STATIC_ALLOC_H
#define EK_STATIC_ALLOC_H

#include "ek/conf_internal.h"

#if EKCFG_STATIC_ALLOC == 1

#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 静态对象初始化回调
 * @return 0 成功，负值表示该对象初始化失败
 */
typedef int (*_ek_static_alloc_init_fn_t)(void);

/**
 * @brief 静态对象注册项（顺序已编码进链接器输入段名，链接期由 SORT 完成排序）
 */
typedef struct
{
    const char *name; /**< 实例名，失败日志使用 */
    _ek_static_alloc_init_fn_t fn; /**< 初始化回调 */
} ek_static_alloc_item_t;

/* ========== 静态初始化顺序 ========== */
/*
 * 同一 order（支持 0..99）不保证相对顺序，存在依赖的组件必须使用不同 order。
 * 新增 EK_DEFINE_* 时在这里补一个 EK_STATIC_ALLOC_ORDER_*，不要写裸数字。
 */

#    define EK_STATIC_ALLOC_ORDER_HEAP       (5)
#    define EK_STATIC_ALLOC_ORDER_SLAB       (6)
#    define EK_STATIC_ALLOC_ORDER_STACK      (10)
#    define EK_STATIC_ALLOC_ORDER_RINGBUF    (10)
#    define EK_STATIC_ALLOC_ORDER_SNAPSHOT   (10)
#    define EK_STATIC_ALLOC_ORDER_STREAMBUF  (10)
#    define EK_STATIC_ALLOC_ORDER_EVOKE      (20)
#    define EK_STATIC_ALLOC_ORDER_PT         (20)
#    define EK_STATIC_ALLOC_ORDER_VFS_PATH   (30)
#    define EK_STATIC_ALLOC_ORDER_DEV_BUS    (32)
#    define EK_STATIC_ALLOC_ORDER_DEV        (35)
#    define EK_STATIC_ALLOC_ORDER_ARCH_IRQ   (40)
#    define EK_STATIC_ALLOC_ORDER_OS_THREAD  (50)
#    define EK_STATIC_ALLOC_ORDER_OS_SEM     (51)
#    define EK_STATIC_ALLOC_ORDER_OS_MUTEX   (52)
#    define EK_STATIC_ALLOC_ORDER_OS_MSGQ    (53)
#    define EK_STATIC_ALLOC_ORDER_OS_CONDVAR (54)
#    define EK_STATIC_ALLOC_ORDER_OS_BARRIER (55)
#    define EK_STATIC_ALLOC_ORDER_OS_FIFO    (56)
#    define EK_STATIC_ALLOC_ORDER_OS_WORKQ   (57)
#    define EK_STATIC_ALLOC_ORDER_OS_RWLOCK  (58)
#    define EK_STATIC_ALLOC_ORDER_OS_EVENT   (59)
#    define EK_STATIC_ALLOC_ORDER_OS_TIMER   (60)

#    define _EK_STATIC_ALLOC_JOIN2(a, b)     a##b
#    define _EK_STATIC_ALLOC_JOIN(a, b)      _EK_STATIC_ALLOC_JOIN2(a, b)
#    define _EK_STATIC_ALLOC_STRING2(x)      #x
#    define _EK_STATIC_ALLOC_STRING(x)       _EK_STATIC_ALLOC_STRING2(x)

/**
 * @brief 将静态对象初始化回调登记到 .ek_static_alloc 段
 * @param instance 对象实例名，同一翻译单元内必须唯一
 * @param order    初始化顺序（0..99），数值越小越先执行
 * @param fn       返回 int（0 成功、负值失败）的初始化函数
 */
#    define EK_STATIC_ALLOC_REGISTER(instance, order, fn)                                            \
        static const ek_static_alloc_item_t _EK_STATIC_ALLOC_JOIN(__ek_static_alloc_item_, instance) \
        __EK_USED __EK_SECTION(".ek_static_alloc." EK_PP_PAD2_STR(order))                            \
            __EK_ALIGNED(sizeof(void *)) = { _EK_STATIC_ALLOC_STRING(instance), (fn) }

/**
 * @brief 扫描注册段并按 order 初始化全部静态对象
 *
 * @note EKCFG_EXPORT == 1 时由 ek_export_init() 自动调用。
 *       未启用 ek_export 时，必须在堆初始化之后手动调用本函数。
 */
void ek_static_alloc_init(void);

/**
 * @brief 查询最近一次静态初始化的首个错误
 * @return 0 全部成功，否则为第一个失败项的错误码
 */
int ek_static_alloc_get_init_error(void);

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* EK_STATIC_ALLOC_H */
