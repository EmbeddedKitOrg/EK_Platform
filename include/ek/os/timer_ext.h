/**
 * @file timer_ext.h
 * @brief RTOS 无滴答硬件定时器位宽扩展内联辅助接口
 * @author N1netyNine99
 *
 * 将任意 1..32 位递增硬件计数器（如 16/24/32 位通用定时器）扩展为 64 位单调时钟，
 * 并封装单次比较闹钟的目标值回绕计算与短超时越界判定，降低 BSP 定时器移植出错率。
 */

#ifndef EK_OS_TIMER_EXT_H
#define EK_OS_TIMER_EXT_H

#include "ek/conf_internal.h"

#if EKCFG_RTOS == 1

#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 硬件定时器高位扩展状态
 *
 * @note 所有读写操作均需在关中断临界区（如 ek_arch_irq_lock()）或溢出中断内执行。
 */
typedef struct
{
    uint64_t high; /**< 溢出累计的高位计数（每次溢出递增 1ULL << bits） */
    uint8_t bits; /**< 硬件计数器位宽（有效范围 1..32，如 16 / 24 / 32） */
} ek_os_timer_ext_t;

/**
 * @brief 静态初始化定时器扩展状态
 * @param bit_width 硬件计数器位宽（1..32，如 16 / 24 / 32）
 */
#    define EK_OS_TIMER_EXT_INIT(bit_width) { .high = 0ULL, .bits = (uint8_t)(bit_width) }

/**
 * @brief 获取硬件计数器位宽对应的有效掩码（即周期重载值 ARR）
 * @param ext 定时器扩展状态指针（不可为 NULL，且 bits 须在 1..32 范围内）
 * @return 掩码值（16 位返回 0xFFFFU，24 位返回 0xFFFFFFU，32 位返回 0xFFFFFFFFU）
 */
__EK_STATIC_INLINE uint32_t ek_os_timer_ext_mask(const ek_os_timer_ext_t *ext)
{
    return (uint32_t)((1ULL << ext->bits) - 1ULL);
}

/**
 * @brief 复位高位累计计数（在硬件定时器初始化、计数器清零时调用）
 * @param ext 定时器扩展状态指针（不可为 NULL）
 */
__EK_STATIC_INLINE void ek_os_timer_ext_reset(ek_os_timer_ext_t *ext)
{
    ext->high = 0ULL;
}

/**
 * @brief 在硬件计数器溢出中断中累加高位计数
 * @param ext 定时器扩展状态指针（不可为 NULL）
 * @note 应在清完硬件溢出中断标志后调用。
 */
__EK_STATIC_INLINE void ek_os_timer_ext_overflow(ek_os_timer_ext_t *ext)
{
    ext->high += (1ULL << ext->bits);
}

/**
 * @brief 在 now() 临界区内同步尚未被溢出 ISR 消费的硬件溢出事件
 *
 * 用于解决“计数器刚回绕、溢出标志已置位，但因当前关中断导致溢出 ISR 尚未运行”
 * 造成的 64 位时间倒退问题。
 *
 * @param ext              定时器扩展状态指针（不可为 NULL）
 * @param cnt              当前硬件计数器读数
 * @param overflow_pending 硬件溢出标志是否处于挂起状态
 * @return true  已代为累加本次溢出，调用方必须立即清除硬件溢出标志防止 ISR 重复累加
 * @return false 无需处理（未溢出，或 cnt 是在溢出发生前读到的高半区值）
 *
 * @warning 调用方必须在关中断临界区内严格按「先读 cnt，再读 overflow_pending」的顺序采样，
 *          否则无法区分溢出发生在读 cnt 之前还是之后。
 */
__EK_STATIC_INLINE bool ek_os_timer_ext_sync_overflow(ek_os_timer_ext_t *ext, uint32_t cnt, bool overflow_pending)
{
    if (!overflow_pending) return false;

    uint32_t mask = ek_os_timer_ext_mask(ext);
    uint32_t half = (uint32_t)(1ULL << (ext->bits - 1U));
    if ((cnt & mask) < half)
    {
        ext->high += (1ULL << ext->bits);
        return true;
    }
    return false;
}

/**
 * @brief 拼接高位累计值与当前硬件计数器读数，得到 64 位单调时间戳
 * @param ext 定时器扩展状态指针（不可为 NULL）
 * @param cnt 当前硬件计数器读数
 * @return 64 位单调时间戳（单位与硬件计数器一致）
 */
__EK_STATIC_INLINE uint64_t ek_os_timer_ext_now(const ek_os_timer_ext_t *ext, uint32_t cnt)
{
    return ext->high + (uint64_t)(cnt & ek_os_timer_ext_mask(ext));
}

/**
 * @brief 计算单次比较闹钟的目标计数值（自动半量程截断并按位宽回绕）
 *
 * 为避免超长超时绕过比较点，超过半量程（mask >> 1）的 delta 会自动截断为半量程；
 * 届时提前唤醒一次后由内核重新下发剩余时长即可。
 *
 * @param ext   定时器扩展状态指针（不可为 NULL）
 * @param cnt   当前硬件计数器读数
 * @param delta 相对超时步长（单位与硬件计数器一致；<= 0 时直接返回 cnt & mask）
 * @return 可直接写入硬件比较寄存器的目标计数值（已按位宽掩码截断）
 */
__EK_STATIC_INLINE uint32_t ek_os_timer_ext_calc_target(const ek_os_timer_ext_t *ext, uint32_t cnt, int64_t delta)
{
    uint32_t mask = ek_os_timer_ext_mask(ext);
    if (delta <= 0) return cnt & mask;

    uint32_t max_delta = mask >> 1U;
    uint32_t step = (delta > (int64_t)max_delta) ? max_delta : (uint32_t)delta;
    return (cnt + step) & mask;
}

/**
 * @brief 判定比较目标值是否已被硬件计数器追上或越过（任意位宽安全回绕判定）
 *
 * 在写入比较寄存器并开启比较中断后再读取一次 now_cnt 调用本函数；
 * 若返回 true，说明极短超时已在配置期间被计数器越过，BSP 应主动软件触发比较中断以防漏唤醒。
 *
 * @param ext     定时器扩展状态指针（不可为 NULL）
 * @param target  由 ek_os_timer_ext_calc_target() 计算出的比较目标值
 * @param now_cnt 写完比较寄存器后重新读取的当前硬件计数值
 * @return true  目标时刻已到达或被越过（应立即软件触发比较中断）
 * @return false 目标时刻尚未到达，等待硬件比较匹配即可
 */
__EK_STATIC_INLINE bool ek_os_timer_ext_is_expired(const ek_os_timer_ext_t *ext, uint32_t target, uint32_t now_cnt)
{
    uint8_t shift = (uint8_t)(32U - ext->bits);
    return (int32_t)((uint32_t)(target - now_cnt) << shift) <= 0;
}

#    ifdef __cplusplus
}
#    endif

#endif /* EKCFG_RTOS == 1 */

#endif /* EK_OS_TIMER_EXT_H */
