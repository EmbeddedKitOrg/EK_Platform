/**
 * @file i2c_bus.h
 * @brief I2C 总线控制器与从机通信描述符接口
 * @author N1netyNine99
 */

#ifndef EK_I2C_BUS_H
#define EK_I2C_BUS_H

#include "ek/conf_internal.h"

#if EKCFG_DEV == 1

#    include "ek/core/def.h"
#    include "ek/container/list.h"

#    if EKCFG_RTOS == 1
#        include "ek/os/kernel.h"
#        include "ek/os/mutex.h"
#    endif

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief I2C 消息传输标志
 */
#    define EK_I2C_WR          (0U) /**< 写方向（主机 -> 从机，默认） */
#    define EK_I2C_RD          (1U << 0) /**< 读方向（从机 -> 主机） */
#    define EK_I2C_ADDR_10BIT  (1U << 1) /**< 使用 10-bit 从机地址（默认 7-bit） */
#    define EK_I2C_NO_START    (1U << 2) /**< 续接上一段同方向数据，不发送 Repeated START 与地址字节 */
#    define EK_I2C_IGNORE_NACK (1U << 3) /**< 忽略从机 NACK（若硬件/软件实现支持） */
#    define EK_I2C_NO_STOP     (1U << 4) /**< 本段结束后不发 STOP 条件 */

/**
 * @brief I2C 总线内部状态标志
 */
#    define EK_I2C_BUS_FLAG_NONE       (0U)
#    define EK_I2C_BUS_FLAG_REGISTERED (1U << 0) /**< 内部标志：已挂入全局 I2C 总线链表 */

typedef struct ek_i2c_msg ek_i2c_msg_t;
typedef struct ek_i2c_bus_ops ek_i2c_bus_ops_t;
typedef struct ek_i2c_bus ek_i2c_bus_t;
typedef struct ek_i2c_dev ek_i2c_dev_t;

/**
 * @brief 单条 I2C 传输消息
 * @note 传入多条消息数组时，控制器在相邻消息之间发 Repeated START（除非后一条带 EK_I2C_NO_START），
 *       在最后一条结束后发 STOP（除非带 EK_I2C_NO_STOP）。
 */
struct ek_i2c_msg
{
    uint16_t addr; /**< 7-bit 或 10-bit 从机地址（未左移，如 0x50） */
    uint16_t flags; /**< 传输标志位，见 EK_I2C_* */
    uint8_t *buf; /**< 数据缓冲区（len == 0 时可为 NULL） */
    size_t len; /**< 本条消息的字节数 */
};

/**
 * @brief I2C 总线底层硬件操作表（由 BSP 实现）
 */
struct ek_i2c_bus_ops
{
    /**
     * @brief 执行一组完整的 I2C 消息事务（必选）
     * @param bus  I2C 总线对象
     * @param msgs 消息数组
     * @param num  消息条数（>= 1）
     * @return 0 成功；负数 errno 失败（如 -ENXIO 无应答 NACK、-ETIMEDOUT 超时、-EIO 仲裁丢失/总线错误）
     * @note 互斥加解锁由 i2c_bus 核心负责，本回调专注实现 START / Repeated START / 数据收发 / STOP。
     */
    int (*xfer)(ek_i2c_bus_t *bus, const ek_i2c_msg_t *msgs, size_t num);

    /**
     * @brief 探测指定地址是否存在应答从机（可选）
     * @param bus   I2C 总线对象
     * @param addr  从机地址
     * @param flags 地址标志（0 或 EK_I2C_ADDR_10BIT）
     * @return 0 探测到从机；负数 errno（如 -ENODEV / -ENXIO）表示无应答
     * @note 未实现时，ek_i2c_bus_probe() 会退化为发送 0 字节写事务进行探测。
     */
    int (*probe)(ek_i2c_bus_t *bus, uint16_t addr, uint16_t flags);

    /**
     * @brief 总线死锁恢复与控制器复位（可选）
     * @param bus I2C 总线对象
     * @return 0 成功；负数 errno 失败
     * @note 通常用于 SDA 被从机拉死时发 9 个 SCL 时钟脉冲 + STOP 并重配外设。
     */
    int (*reset)(ek_i2c_bus_t *bus);
};

/**
 * @brief I2C 总线控制器对象
 * @note 由 BSP 持有，生命周期须覆盖挂载在该总线上的所有从机；
 *       启用 EKCFG_RTOS == 1 时内置静态互斥锁（不依赖堆分配）。
 */
struct ek_i2c_bus
{
    ek_list_node_t node; /**< 侵入式链表节点，挂入全局 I2C 总线链表 */
    const char *name; /**< 总线名（单段，不含 '/'，如 "i2c1"；注册期间须保持有效） */
    const ek_i2c_bus_ops_t *ops; /**< 硬件操作表，不可为 NULL */
    void *priv; /**< BSP 私有上下文（如外设基址、GPIO 信息、超时配置） */
    uint16_t flags; /**< 内部状态标志，见 EK_I2C_BUS_FLAG_* */
#    if EKCFG_RTOS == 1
    ek_os_mutex_t *lock; /**< 总线互斥锁句柄（支持同线程重入与优先级继承） */
    EK_OS_MUTEX_STATIC_BUF(lock_buf); /**< 静态互斥锁控制块存储区 */
#    endif
};

/**
 * @brief I2C 从机通信描述符（驱动内部组合使用，不注册到 dev.c / VFS）
 */
struct ek_i2c_dev
{
    ek_i2c_bus_t *bus; /**< 所属 I2C 总线指针 */
    uint16_t addr; /**< 7-bit 或 10-bit 从机地址（未左移，如 0x50） */
    uint16_t flags; /**< 默认地址标志（如 0 或 EK_I2C_ADDR_10BIT） */
};

/**
 * @brief 注册一条 I2C 总线到全局总线链表
 * @param bus  总线对象（由 BSP 持有）
 * @param name 总线名（单段，不含 '/'，如 "i2c1"）
 * @param ops  硬件操作表（ops 及 ops->xfer 不可为 NULL）
 * @param priv BSP 私有上下文，可为 NULL
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法或总线已注册
 * @retval -EEXIST 同名 I2C 总线已存在
 * @retval -ENOMEM 启用 RTOS 时静态互斥锁初始化失败
 */
int ek_i2c_bus_register(ek_i2c_bus_t *bus, const char *name, const ek_i2c_bus_ops_t *ops, void *priv);

/**
 * @brief 注销一条 I2C 总线
 * @param bus I2C 总线对象
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法或总线未注册
 */
int ek_i2c_bus_unregister(ek_i2c_bus_t *bus);

/**
 * @brief 按名字查找已注册的 I2C 总线
 * @param name 总线名（如 "i2c1"）
 * @return 总线对象指针；未找到或参数非法返回 NULL
 */
ek_i2c_bus_t *ek_i2c_bus_find(const char *name);

/**
 * @brief 获取 I2C 总线互斥锁（用于跨多次传输的原子事务）
 * @param bus     I2C 总线对象
 * @param timeout 超时时间（内核时间基计数，< 0 表示永久等待，0 表示非阻塞试探；未开 RTOS 时忽略）
 * @return 0 成功；负数 errno 失败（如 -EPERM 在 ISR 中调用、-ETIMEDOUT 超时）
 * @note 未启用 RTOS 或调度器尚未启动时自动退化为无锁直接返回 0；
 *       RTOS 互斥锁支持同一线程重入，持锁期间可安全调用 ek_i2c_bus_transfer()。
 */
int ek_i2c_bus_lock(ek_i2c_bus_t *bus, int64_t timeout);

/**
 * @brief 释放 I2C 总线互斥锁
 * @param bus I2C 总线对象
 * @return 0 成功；负数 errno 失败
 * @note 未启用 RTOS 或调度器尚未启动时直接返回 0。
 */
int ek_i2c_bus_unlock(ek_i2c_bus_t *bus);

/**
 * @brief 在 I2C 总线上执行一组原子消息事务
 * @param bus  I2C 总线对象
 * @param msgs 消息数组
 * @param num  消息条数（>= 1）
 * @return 0 成功；负数 errno 失败
 * @note 内部自动加解锁，适合多段组合事务（如 Repeated START）与总线级调试。
 */
int ek_i2c_bus_transfer(ek_i2c_bus_t *bus, const ek_i2c_msg_t *msgs, size_t num);

/**
 * @brief 探测总线上指定地址是否存在从机
 * @param bus   I2C 总线对象
 * @param addr  从机地址
 * @param flags 地址标志（0 或 EK_I2C_ADDR_10BIT）
 * @return 0 存在应答从机；负数 errno 失败
 */
int ek_i2c_bus_probe(ek_i2c_bus_t *bus, uint16_t addr, uint16_t flags);

/**
 * @brief 恢复异常卡死的 I2C 总线
 * @param bus I2C 总线对象
 * @return 0 成功；-ENOTSUP 未实现 reset；其他负数 errno 失败
 */
int ek_i2c_bus_reset(ek_i2c_bus_t *bus);

/**
 * @brief 初始化一个 I2C 从机通信描述符
 * @param dev   从机描述符指针
 * @param bus   所属 I2C 总线指针
 * @param addr  7-bit 或 10-bit 从机地址（未左移）
 * @param flags 默认地址标志（如 0 或 EK_I2C_ADDR_10BIT）
 * @return 0 成功；-EINVAL 参数非法
 */
int ek_i2c_dev_init(ek_i2c_dev_t *dev, ek_i2c_bus_t *bus, uint16_t addr, uint16_t flags);

/**
 * @brief 向 I2C 从机写入一段数据
 * @param dev I2C 从机描述符
 * @param tx  发送缓冲区
 * @param len 发送字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_i2c_write(ek_i2c_dev_t *dev, const void *tx, size_t len)
{
    if (!dev) return -EINVAL;

    const ek_i2c_msg_t msg = {
        .addr = dev->addr,
        .flags = (uint16_t)(dev->flags | EK_I2C_WR),
        .buf = (uint8_t *)(uintptr_t)tx,
        .len = len,
    };
    return ek_i2c_bus_transfer(dev->bus, &msg, 1U);
}

/**
 * @brief 从 I2C 从机读取一段数据
 * @param dev I2C 从机描述符
 * @param rx  接收缓冲区
 * @param len 读取字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_i2c_read(ek_i2c_dev_t *dev, void *rx, size_t len)
{
    if (!dev) return -EINVAL;

    const ek_i2c_msg_t msg = {
        .addr = dev->addr,
        .flags = (uint16_t)(dev->flags | EK_I2C_RD),
        .buf = (uint8_t *)rx,
        .len = len,
    };
    return ek_i2c_bus_transfer(dev->bus, &msg, 1U);
}

/**
 * @brief 单次持锁事务内先写后读（START -> 写 -> Repeated START -> 读 -> STOP）
 * @param dev    I2C 从机描述符
 * @param tx     写缓冲区（如寄存器地址）
 * @param tx_len 写字节数
 * @param rx     读缓冲区
 * @param rx_len 读字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_i2c_write_read(ek_i2c_dev_t *dev, const void *tx, size_t tx_len, void *rx, size_t rx_len)
{
    if (!dev) return -EINVAL;

    const ek_i2c_msg_t msgs[2] = {
        {
         .addr = dev->addr,
         .flags = (uint16_t)(dev->flags | EK_I2C_WR),
         .buf = (uint8_t *)(uintptr_t)tx,
         .len = tx_len,
         },
        {
         .addr = dev->addr,
         .flags = (uint16_t)(dev->flags | EK_I2C_RD),
         .buf = (uint8_t *)rx,
         .len = rx_len,
         },
    };
    return ek_i2c_bus_transfer(dev->bus, msgs, 2U);
}

/**
 * @brief 读取 8-bit 寄存器地址开始的连续字节
 * @param dev  I2C 从机描述符
 * @param reg  8-bit 寄存器地址
 * @param data 接收缓冲区
 * @param len  读取字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_i2c_read_reg(ek_i2c_dev_t *dev, uint8_t reg, void *data, size_t len)
{
    return ek_i2c_write_read(dev, &reg, 1U, data, len);
}

/**
 * @brief 向 8-bit 寄存器地址写入连续字节（使用 EK_I2C_NO_START 避免栈上拼包拷贝）
 * @param dev  I2C 从机描述符
 * @param reg  8-bit 寄存器地址
 * @param data 待写入数据缓冲区
 * @param len  写入字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_i2c_write_reg(ek_i2c_dev_t *dev, uint8_t reg, const void *data, size_t len)
{
    if (!dev) return -EINVAL;

    const ek_i2c_msg_t msgs[2] = {
        {
         .addr = dev->addr,
         .flags = (uint16_t)(dev->flags | EK_I2C_WR),
         .buf = &reg,
         .len = 1U,
         },
        {
         .addr = dev->addr,
         .flags = (uint16_t)(dev->flags | EK_I2C_WR | EK_I2C_NO_START),
         .buf = (uint8_t *)(uintptr_t)data,
         .len = len,
         },
    };
    return ek_i2c_bus_transfer(dev->bus, msgs, 2U);
}

#    ifdef __cplusplus
}
#    endif

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一条 I2C 总线并自动注册
 * @param handle 同一翻译单元内唯一的总线变量名（static ek_i2c_bus_t）
 * @param name   总线名（单段，不含 '/'）
 * @param ops    I2C 总线硬件操作表
 * @param priv   BSP 私有上下文
 * @note 初始化顺序 EK_STATIC_ALLOC_ORDER_DEV_BUS 早于 EK_STATIC_ALLOC_ORDER_DEV。
 */
#        define EK_DEFINE_DEV_I2C_BUS(handle, name, ops, priv)                \
            static ek_i2c_bus_t handle;                                       \
            static int _static_alloc_init_##handle(void)                      \
            {                                                                 \
                return ek_i2c_bus_register(&(handle), (name), (ops), (priv)); \
            }                                                                 \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_DEV_BUS, _static_alloc_init_##handle)

#    endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* EKCFG_DEV == 1 */

#endif // EK_I2C_BUS_H
