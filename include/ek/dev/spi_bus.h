/**
 * @file spi_bus.h
 * @brief SPI 总线控制器与从机通信描述符接口
 * @author N1netyNine99
 */

#ifndef EK_SPI_BUS_H
#define EK_SPI_BUS_H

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
 * @brief SPI 传输模式与位序标志
 */
#    define EK_SPI_CPHA      (1U << 0) /**< 时钟相位：第 2 个时钟沿采样 */
#    define EK_SPI_CPOL      (1U << 1) /**< 时钟极性：空闲时钟为高电平 */
#    define EK_SPI_MODE_0    (0U) /**< CPOL=0, CPHA=0 */
#    define EK_SPI_MODE_1    (EK_SPI_CPHA) /**< CPOL=0, CPHA=1 */
#    define EK_SPI_MODE_2    (EK_SPI_CPOL) /**< CPOL=1, CPHA=0 */
#    define EK_SPI_MODE_3    (EK_SPI_CPOL | EK_SPI_CPHA) /**< CPOL=1, CPHA=1 */
#    define EK_SPI_LSB_FIRST (1U << 2) /**< 低位先行（默认高位先行 MSB） */
#    define EK_SPI_CS_HIGH   (1U << 3) /**< 片选高电平有效（默认低电平有效） */

/**
 * @brief SPI 总线内部状态标志
 */
#    define EK_SPI_BUS_FLAG_NONE       (0U)
#    define EK_SPI_BUS_FLAG_REGISTERED (1U << 0) /**< 内部标志：已挂入全局 SPI 总线链表 */

typedef struct ek_spi_cfg ek_spi_cfg_t;
typedef struct ek_spi_msg ek_spi_msg_t;
typedef struct ek_spi_bus_ops ek_spi_bus_ops_t;
typedef struct ek_spi_bus ek_spi_bus_t;
typedef struct ek_spi_dev ek_spi_dev_t;

/**
 * @brief SPI 从机通信参数配置
 */
struct ek_spi_cfg
{
    uint32_t max_hz; /**< 最大时钟频率（Hz），如 EK_FREQ_M(15) */
    uint8_t mode; /**< 模式与标志组合，见 EK_SPI_MODE_* / EK_SPI_LSB_FIRST / EK_SPI_CS_HIGH */
    uint8_t bits_per_word; /**< 每帧位宽（通常为 8 或 16；传 0 默认按 8 处理） */
};

/**
 * @brief 单段 SPI 传输消息（多段数组可在单次片选期间完成零拷贝分散聚合传输）
 * @note tx_buf 为 NULL 时发送哑字节（通常为 0xFF）；rx_buf 为 NULL 时丢弃接收字节；
 *       两者同时非 NULL 表示全双工收发。
 */
struct ek_spi_msg
{
    const void *tx_buf; /**< 发送缓冲区，可为 NULL */
    void *rx_buf; /**< 接收缓冲区，可为 NULL */
    size_t len; /**< 本段传输字节数 */
};

/**
 * @brief SPI 总线底层硬件操作表（由 BSP 实现）
 */
struct ek_spi_bus_ops
{
    /**
     * @brief 配置 SPI 控制器硬件参数（可选）
     * @param bus SPI 总线对象
     * @param cfg 目标从机的时钟、模式与位宽配置
     * @return 0 成功；负数 errno 失败
     * @note 仅当总线切换不同从机（bus->owner != dev）时由 spi_bus 核心调用。
     */
    int (*configure)(ek_spi_bus_t *bus, const ek_spi_cfg_t *cfg);

    /**
     * @brief 控制总线内置片选引脚（可选）
     * @param bus    SPI 总线对象
     * @param cs_id  从机片选编号（来自 ek_spi_dev_t::cs_id）
     * @param active true 表示选中从机（拉有效），false 表示释放从机（拉无效）
     * @note 当从机未提供自定义 cs_ctrl 回调时由 spi_bus 核心调用。
     */
    void (*cs_set)(ek_spi_bus_t *bus, uint16_t cs_id, bool active);

    /**
     * @brief 在片选保持有效期间顺序执行多段传输（必选）
     * @param bus  SPI 总线对象
     * @param msgs 传输消息数组
     * @param num  消息段数（>= 1）
     * @return 0 成功；负数 errno 失败
     * @note 片选拉低/拉高与互斥加解锁均由 spi_bus 核心负责，本回调只管收发数据与等待总线空闲。
     */
    int (*xfer)(ek_spi_bus_t *bus, const ek_spi_msg_t *msgs, size_t num);

    /**
     * @brief 复位 SPI 总线并释放全部片选（可选）
     * @param bus SPI 总线对象
     * @return 0 成功；负数 errno 失败
     */
    int (*reset)(ek_spi_bus_t *bus);
};

/**
 * @brief SPI 总线控制器对象
 * @note 由 BSP 持有，生命周期须覆盖挂载在该总线上的所有从机；
 *       启用 EKCFG_RTOS == 1 时内置静态互斥锁（不依赖堆分配）。
 */
struct ek_spi_bus
{
    ek_list_node_t node; /**< 侵入式链表节点，挂入全局 SPI 总线链表 */
    const char *name; /**< 总线名（单段，不含 '/'，如 "spi4"；注册期间须保持有效） */
    const ek_spi_bus_ops_t *ops; /**< 硬件操作表，不可为 NULL */
    void *priv; /**< BSP 私有上下文（如外设基址、片选引脚表） */
    const ek_spi_dev_t *owner; /**< 上次完成配置的从机指针，用于避免重复重配硬件 */
    uint16_t flags; /**< 内部状态标志，见 EK_SPI_BUS_FLAG_* */
#    if EKCFG_RTOS == 1
    ek_os_mutex_t *lock; /**< 总线互斥锁句柄（支持同线程重入与优先级继承） */
    EK_OS_MUTEX_STATIC_BUF(lock_buf); /**< 静态互斥锁控制块存储区 */
#    endif
};

/**
 * @brief SPI 从机通信描述符（驱动内部组合使用，不注册到 dev.c / VFS）
 */
struct ek_spi_dev
{
    ek_spi_bus_t *bus; /**< 所属 SPI 总线指针 */
    ek_spi_cfg_t cfg; /**< 本从机所需的时钟、模式与位宽配置 */
    uint16_t cs_id; /**< 总线内片选编号（cs_ctrl 为 NULL 时传给 bus->ops->cs_set） */
    void (*cs_ctrl)(bool active, void *arg); /**< 可选自定义片选回调；非 NULL 时优先于 bus->ops->cs_set */
    void *cs_arg; /**< 透传给 cs_ctrl 的私有参数 */
};

/**
 * @brief 注册一条 SPI 总线到全局总线链表
 * @param bus  总线对象（由 BSP 持有）
 * @param name 总线名（单段，不含 '/'，如 "spi4"）
 * @param ops  硬件操作表（ops 及 ops->xfer 不可为 NULL）
 * @param priv BSP 私有上下文，可为 NULL
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法或总线已注册
 * @retval -EEXIST 同名 SPI 总线已存在
 * @retval -ENOMEM 启用 RTOS 时静态互斥锁初始化失败
 */
int ek_spi_bus_register(ek_spi_bus_t *bus, const char *name, const ek_spi_bus_ops_t *ops, void *priv);

/**
 * @brief 注销一条 SPI 总线
 * @param bus SPI 总线对象
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法或总线未注册
 */
int ek_spi_bus_unregister(ek_spi_bus_t *bus);

/**
 * @brief 按名字查找已注册的 SPI 总线
 * @param name 总线名（如 "spi4"）
 * @return 总线对象指针；未找到或参数非法返回 NULL
 */
ek_spi_bus_t *ek_spi_bus_find(const char *name);

/**
 * @brief 获取 SPI 总线互斥锁（用于跨多次传输的原子事务）
 * @param bus     SPI 总线对象
 * @param timeout 超时时间（内核时间基计数，< 0 表示永久等待，0 表示非阻塞试探；未开 RTOS 时忽略）
 * @return 0 成功；负数 errno 失败（如 -EPERM 在 ISR 中调用、-ETIMEDOUT 超时）
 * @note 未启用 RTOS 或调度器尚未启动时自动退化为无锁直接返回 0；
 *       RTOS 互斥锁支持同一线程重入，持锁期间可安全调用 ek_spi_transfer()。
 */
int ek_spi_bus_lock(ek_spi_bus_t *bus, int64_t timeout);

/**
 * @brief 释放 SPI 总线互斥锁
 * @param bus SPI 总线对象
 * @return 0 成功；负数 errno 失败
 * @note 未启用 RTOS 或调度器尚未启动时直接返回 0。
 */
int ek_spi_bus_unlock(ek_spi_bus_t *bus);

/**
 * @brief 复位 SPI 总线并清空当前从机配置缓存
 * @param bus SPI 总线对象
 * @return 0 成功；-ENOTSUP 未实现 reset；其他负数 errno 失败
 */
int ek_spi_bus_reset(ek_spi_bus_t *bus);

/**
 * @brief 初始化一个 SPI 从机通信描述符
 * @param dev   从机描述符指针
 * @param bus   所属 SPI 总线指针
 * @param cs_id 片选编号
 * @param cfg   从机通信参数配置
 * @return 0 成功；-EINVAL 参数非法
 * @note 如需自定义 GPIO 片选，可在调用本函数后设置 dev->cs_ctrl 与 dev->cs_arg。
 */
int ek_spi_dev_init(ek_spi_dev_t *dev, ek_spi_bus_t *bus, uint16_t cs_id, const ek_spi_cfg_t *cfg);

/**
 * @brief 在单次片选有效期间执行多段 SPI 传输
 * @param dev  SPI 从机描述符
 * @param msgs 传输消息数组
 * @param num  消息段数（>= 1）
 * @return 0 成功；负数 errno 失败
 * @note 内部自动完成：加总线锁 -> 按需重配控制器 -> 拉有效片选 -> ops->xfer -> 释放片选 -> 解锁。
 */
int ek_spi_transfer(ek_spi_dev_t *dev, const ek_spi_msg_t *msgs, size_t num);

/**
 * @brief 向 SPI 从机写入一段数据
 * @param dev SPI 从机描述符
 * @param tx  发送缓冲区
 * @param len 发送字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_spi_write(ek_spi_dev_t *dev, const void *tx, size_t len)
{
    const ek_spi_msg_t msg = { .tx_buf = tx, .rx_buf = NULL, .len = len };
    return ek_spi_transfer(dev, &msg, 1U);
}

/**
 * @brief 从 SPI 从机读取一段数据
 * @param dev SPI 从机描述符
 * @param rx  接收缓冲区
 * @param len 读取字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_spi_read(ek_spi_dev_t *dev, void *rx, size_t len)
{
    const ek_spi_msg_t msg = { .tx_buf = NULL, .rx_buf = rx, .len = len };
    return ek_spi_transfer(dev, &msg, 1U);
}

/**
 * @brief 单次片选内先写后读（如发指令+地址后读数据）
 * @param dev    SPI 从机描述符
 * @param tx     发送缓冲区
 * @param tx_len 发送字节数
 * @param rx     接收缓冲区
 * @param rx_len 读取字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int ek_spi_write_then_read(ek_spi_dev_t *dev, const void *tx, size_t tx_len, void *rx, size_t rx_len)
{
    const ek_spi_msg_t msgs[2] = {
        { .tx_buf = tx,   .rx_buf = NULL, .len = tx_len },
        { .tx_buf = NULL, .rx_buf = rx,   .len = rx_len },
    };
    return ek_spi_transfer(dev, msgs, 2U);
}

/**
 * @brief 单次片选内连续写入两段缓冲区（零拷贝，适合指令头 + 数据载荷）
 * @param dev     SPI 从机描述符
 * @param tx0     第一段发送缓冲区（如指令与地址）
 * @param tx0_len 第一段字节数
 * @param tx1     第二段发送缓冲区（如页数据）
 * @param tx1_len 第二段字节数
 * @return 0 成功；负数 errno 失败
 */
__EK_STATIC_INLINE int
ek_spi_write_then_write(ek_spi_dev_t *dev, const void *tx0, size_t tx0_len, const void *tx1, size_t tx1_len)
{
    const ek_spi_msg_t msgs[2] = {
        { .tx_buf = tx0, .rx_buf = NULL, .len = tx0_len },
        { .tx_buf = tx1, .rx_buf = NULL, .len = tx1_len },
    };
    return ek_spi_transfer(dev, msgs, 2U);
}

#    ifdef __cplusplus
}
#    endif

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

/**
 * @brief 静态声明一条 SPI 总线并自动注册
 * @param handle 同一翻译单元内唯一的总线变量名（static ek_spi_bus_t）
 * @param name   总线名（单段，不含 '/'）
 * @param ops    SPI 总线硬件操作表
 * @param priv   BSP 私有上下文
 * @note 初始化顺序 EK_STATIC_ALLOC_ORDER_DEV_BUS 早于 EK_STATIC_ALLOC_ORDER_DEV。
 */
#        define EK_DEFINE_DEV_SPI_BUS(handle, name, ops, priv)                \
            static ek_spi_bus_t handle;                                       \
            static int _static_alloc_init_##handle(void)                      \
            {                                                                 \
                return ek_spi_bus_register(&(handle), (name), (ops), (priv)); \
            }                                                                 \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_DEV_BUS, _static_alloc_init_##handle)

#    endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* EKCFG_DEV == 1 */

#endif // EK_SPI_BUS_H
