/**
 * @file serial.h
 * @brief 轻量串口字符流设备框架（可选 RX/TX SPSC 无锁环形缓冲 + RTOS 同步唤醒）
 * @author N1netyNine99
 */

#ifndef EK_DEV_SERIAL_H
#define EK_DEV_SERIAL_H

#include "ek/conf_internal.h"

#if (EKCFG_DEV == 1) && (EKCFG_STREAMBUF == 1)

#    include "ek/dev/dev.h"
#    include "ek/container/streambuf.h"

#    if EKCFG_RTOS == 1
#        include "ek/os/mutex.h"
#        include "ek/os/sem.h"
#    endif

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 串口标准 ioctl 控制命令
 */
#    define EK_SERIAL_IOCTL_BASE     (0x5300U)
#    define EK_SERIAL_IOCTL_GET_CFG  (EK_SERIAL_IOCTL_BASE + 1U) /**< 获取串口参数，arg: ek_serial_cfg_t * */
#    define EK_SERIAL_IOCTL_SET_CFG  (EK_SERIAL_IOCTL_BASE + 2U) /**< 设置串口参数，arg: const ek_serial_cfg_t * */
#    define EK_SERIAL_IOCTL_FLUSH_RX (EK_SERIAL_IOCTL_BASE + 3U) /**< 清空接收缓存，arg: NULL */
#    define EK_SERIAL_IOCTL_DRAIN_TX (EK_SERIAL_IOCTL_BASE + 4U) /**< 等待发送缓存与硬件移位寄存器排空，arg: NULL */

/**
 * @brief 串口校验方式
 */
typedef enum ek_serial_parity
{
    EK_SERIAL_PARITY_NONE = 0, /**< 无校验 */
    EK_SERIAL_PARITY_ODD, /**< 奇校验 */
    EK_SERIAL_PARITY_EVEN, /**< 偶校验 */
} ek_serial_parity_t;

/**
 * @brief 串口停止位
 */
typedef enum ek_serial_stop_bits
{
    EK_SERIAL_STOP_1 = 0, /**< 1 位停止位 */
    EK_SERIAL_STOP_1_5, /**< 1.5 位停止位 */
    EK_SERIAL_STOP_2, /**< 2 位停止位 */
} ek_serial_stop_bits_t;

/**
 * @brief 串口硬件流控
 */
typedef enum ek_serial_flow
{
    EK_SERIAL_FLOW_NONE = 0, /**< 无流控 */
    EK_SERIAL_FLOW_RTS_CTS, /**< RTS/CTS 硬件流控 */
} ek_serial_flow_t;

typedef struct ek_serial_cfg ek_serial_cfg_t;
typedef struct ek_serial_ops ek_serial_ops_t;
typedef struct ek_serial ek_serial_t;

/**
 * @brief 串口通信参数
 */
struct ek_serial_cfg
{
    uint32_t baudrate; /**< 波特率（Hz），如 115200 */
    uint8_t data_bits; /**< 数据位宽（通常 7/8/9；传 0 默认按 8 处理） */
    uint8_t stop_bits; /**< 停止位，见 ek_serial_stop_bits_t */
    uint8_t parity; /**< 校验方式，见 ek_serial_parity_t */
    uint8_t flow; /**< 流控方式，见 ek_serial_flow_t */
};

/**
 * @brief 默认串口参数（115200 8N1 无流控）
 */
#    define EK_SERIAL_CFG_DEFAULT            \
        {                                    \
            .baudrate = 115200U,             \
            .data_bits = 8U,                 \
            .stop_bits = EK_SERIAL_STOP_1,   \
            .parity = EK_SERIAL_PARITY_NONE, \
            .flow = EK_SERIAL_FLOW_NONE,     \
        }

/**
 * @brief 串口底层硬件操作表（由 BSP 实现）
 */
struct ek_serial_ops
{
    /**
     * @brief 配置串口硬件参数（可选）
     * @param serial 串口设备对象指针
     * @param cfg    目标串口通信参数
     * @return 0 成功；负数 errno 失败
     */
    int (*configure)(ek_serial_t *serial, const ek_serial_cfg_t *cfg);

    /**
     * @brief 首次打开时启动硬件收发与中断（可选）
     * @param serial 串口设备对象指针
     * @return 0 成功；负数 errno 失败
     * @note 仅在 open_count 从 0 变为 1 时调用。
     */
    int (*startup)(ek_serial_t *serial);

    /**
     * @brief 最后一次关闭时关闭硬件收发与中断（可选）
     * @param serial 串口设备对象指针
     * @note 仅在 open_count 从 1 变为 0 时调用。
     */
    void (*shutdown)(ek_serial_t *serial);

    /**
     * @brief 启动硬件发送（使能 TXE/TBE 中断或触发 DMA）
     * @param serial 串口设备对象指针
     * @note 当配置了 tx_sb 时必选。
     */
    void (*start_tx)(ek_serial_t *serial);

    /**
     * @brief 查询硬件发送缓冲与移位寄存器是否已空（可选，供 DRAIN_TX 使用）
     * @param serial 串口设备对象指针
     * @return true 已全部发送完成；false 仍在发送中
     */
    bool (*tx_empty)(ek_serial_t *serial);

    /**
     * @brief 轮询发送单字节（可选，未配置 tx_sb 时作为发送兜底）
     * @param serial   串口设备对象指针
     * @param ch       待发送字节
     * @param nonblock true 表示非阻塞（发送寄存器满时应立即返回 -EAGAIN）
     * @return >= 0 成功；负数 errno 失败（非阻塞未就绪返回 -EAGAIN）
     */
    int (*putc)(ek_serial_t *serial, uint8_t ch, bool nonblock);

    /**
     * @brief 驱动自定义 ioctl 扩展（可选，未识别的标准命令会透传到此处）
     * @param serial  串口设备对象指针
     * @param request 控制命令码
     * @param arg     命令参数指针（随命令约定，可为 NULL）
     * @return 0 或驱动自定义非负值；负数 errno 失败
     */
    int (*ioctl)(ek_serial_t *serial, uint32_t request, void *arg);
};

/**
 * @brief 串口设备对象（静态分配并嵌入 ek_dev_t）
 */
struct ek_serial
{
    /* ---- 静态配置字段（调用方在注册前可按需填写） ---- */
    ek_serial_cfg_t cfg; /**< 串口配置（baudrate 为 0 时注册自动采用 EK_SERIAL_CFG_DEFAULT） */
    ek_streambuf_t *rx_sb; /**< 可选：接收字节流句柄（为 NULL 时不支持 read） */
    ek_streambuf_t *tx_sb; /**< 可选：发送字节流句柄（为 NULL 时退回 ops->putc） */

    /* ---- 内部运行状态（由 serial 核心维护，静态零初始化即可） ---- */
    ek_dev_t dev; /**< 通用设备基类（存储 name / priv / flags，回调通过 serial->dev.priv 获取上下文） */
    const ek_serial_ops_t *ops; /**< 底层硬件操作表（由 ek_serial_register 绑定） */
    uint16_t open_count; /**< 打开引用计数，用于驱动 0->1 startup 与 1->0 shutdown */

#    if EKCFG_RTOS == 1
    ek_os_sem_t *rx_sem; /**< 接收数据就绪信号量（ISR 唤醒读线程） */
    ek_os_sem_t *tx_sem; /**< 发送空间就绪信号量（ISR 唤醒写线程） */
    ek_os_mutex_t *rx_lock; /**< 多线程读序列化锁 */
    ek_os_mutex_t *tx_lock; /**< 多线程写序列化锁 */
    EK_OS_SEM_STATIC_BUF(rx_sem_buf); /**< rx_sem 静态存储区 */
    EK_OS_SEM_STATIC_BUF(tx_sem_buf); /**< tx_sem 静态存储区 */
    EK_OS_MUTEX_STATIC_BUF(rx_lock_buf); /**< rx_lock 静态存储区 */
    EK_OS_MUTEX_STATIC_BUF(tx_lock_buf); /**< tx_lock 静态存储区 */
#    endif
};

/**
 * @brief 注册一个静态串口设备
 * @param serial 静态串口对象指针（生命周期须覆盖整个注册期间）
 * @param name   设备名（单段，不含 '/'，如 "uart0"；存入 serial->dev.name）
 * @param ops    底层串口硬件操作表，不可为 NULL
 * @param priv   BSP 私有上下文（存入 serial->dev.priv，可为 NULL）
 * @param flags  设备属性标志，见 EK_DEV_FLAG_*（如 EK_DEV_FLAG_NONE / EK_DEV_FLAG_NO_VFS）
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数无效、串口配置非法、设备已注册，或配置了 tx_sb 但未提供 ops->start_tx
 * @retval -EEXIST 同名设备已存在
 * @retval -ENOMEM RTOS 静态信号量/互斥锁或 VFS 节点初始化失败
 */
int ek_serial_register(ek_serial_t *serial, const char *name, const ek_serial_ops_t *ops, void *priv, uint16_t flags);

/**
 * @brief 注销一个串口设备
 * @param serial 待注销的串口设备对象指针
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL serial 为 NULL 或设备未处于注册状态
 * @retval -EBUSY  设备仍被打开（ref_count > 0）
 */
int ek_serial_unregister(ek_serial_t *serial);

/**
 * @brief 按设备名查找串口设备
 * @param name 设备名（单段，不含 '/'，如 "uart0"）
 * @return 找到的串口对象指针；未找到或同名设备非串口类型时返回 NULL
 */
ek_serial_t *ek_serial_find(const char *name);

/**
 * @brief 中断侧向串口 RX 环形缓冲区喂入一段数据
 * @param serial 串口设备对象指针
 * @param data   收到的数据缓冲区指针
 * @param len    期望写入的字节数
 * @return 实际写入 rx_sb 的字节数（缓冲区满时丢弃剩余字节）
 * @note ISR 安全；RTOS 运行时在写入数据后以 0/1 边沿唤醒阻塞读线程。
 */
size_t ek_serial_rx_push_isr(ek_serial_t *serial, const uint8_t *data, size_t len);

/**
 * @brief 中断侧向串口 RX 环形缓冲区喂入单字节
 * @param serial 串口设备对象指针
 * @param ch     收到的单字节数据
 * @return 1 写入成功；0 缓冲区满或参数无效
 * @note ISR 安全；内部直接调用 ek_serial_rx_push_isr()。
 */
__EK_STATIC_INLINE size_t ek_serial_rx_push_byte_isr(ek_serial_t *serial, uint8_t ch)
{
    return ek_serial_rx_push_isr(serial, &ch, 1U);
}

/**
 * @brief 中断侧从串口 TX 环形缓冲区弹出下一待发送字节
 * @param serial 串口设备对象指针
 * @param ch     输出参数，用于接收弹出的待发送字节
 * @return 0 弹出成功；负数 errno 失败
 * @retval -EINVAL  参数无效或未配置 tx_sb
 * @retval -ENODATA 发送环形缓冲区已空（ISR 应停止发送中断）
 * @note ISR 安全；RTOS 运行时在弹出字节后唤醒阻塞写线程或 DRAIN_TX 等待者。
 */
int ek_serial_tx_pop_isr(ek_serial_t *serial, uint8_t *ch);

/**
 * @brief 获取串口 TX 字节流当前连续待发送线性区地址与长度（零拷贝，供 DMA TX 启动发送）
 * @param serial 串口设备对象指针
 * @param ptr    输出参数，用于接收连续待发送数据首地址（空或参数无效时置为 NULL）
 * @return 当前连续可读字节数；发送缓冲为空、未配置 tx_sb 或参数无效时返回 0
 * @note ISR 安全，亦可在关中断保护下于 start_tx() 回调调用；不会推进消费游标，DMA 发送完成后须调用
 *       ek_serial_tx_dma_done_isr() 释放对应长度。
 */
size_t ek_serial_tx_dma_get_isr(ek_serial_t *serial, const uint8_t **ptr);

/**
 * @brief 通知串口 TX DMA 已完成一批字节发送，释放线性区并唤醒等待线程
 * @param serial 串口设备对象指针
 * @param len    本次 DMA 实际已发送完成的字节数
 * @note ISR 安全；应在 DMA 发送完成中断中先调用本函数释放缓冲，再尝试通过 ek_serial_tx_dma_get_isr() 续发下一段。
 */
void ek_serial_tx_dma_done_isr(ek_serial_t *serial, size_t len);

#    ifdef __cplusplus
}
#    endif

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

#        if defined(__COUNTER__)
#            define _EK_SERIAL_UNIQUE_ID __COUNTER__
#        else
#            define _EK_SERIAL_UNIQUE_ID __LINE__
#        endif

/**
 * @brief 自动绑定字节流缓冲句柄并注册静态串口设备对象
 * @param serial_ptr   已存在的 ek_serial_t 对象指针（如 &s_uart0）
 * @param name         设备名（单段，不含 '/'，如 "uart0"）
 * @param ops          底层串口硬件操作表指针（const ek_serial_ops_t *）
 * @param priv         BSP 私有上下文指针（存入 serial->dev.priv，可为 NULL）
 * @param flags        设备属性标志（如 EK_DEV_FLAG_NONE / EK_DEV_FLAG_NO_VFS）
 * @param rx_sb_handle EK_DEFINE_STREAMBUF 定义的 RX 句柄（可为 NULL）
 * @param tx_sb_handle EK_DEFINE_STREAMBUF 定义的 TX 句柄（可为 NULL）
 */
#        define EK_DEFINE_DEV_SERIAL(serial_ptr, name, ops, priv, flags, rx_sb_handle, tx_sb_handle) \
            _EK_DEFINE_DEV_SERIAL_IMPL(                                                              \
                _EK_SERIAL_UNIQUE_ID, serial_ptr, name, ops, priv, flags, rx_sb_handle, tx_sb_handle)
#        define _EK_DEFINE_DEV_SERIAL_IMPL(id, serial_ptr, name, ops, priv, flags, rx_sb_handle, tx_sb_handle) \
            _EK_DEFINE_DEV_SERIAL_IMPL2(id, serial_ptr, name, ops, priv, flags, rx_sb_handle, tx_sb_handle)
#        define _EK_DEFINE_DEV_SERIAL_IMPL2(id, serial_ptr, name, ops, priv, flags, rx_sb_handle, tx_sb_handle) \
            static int _static_alloc_init_dev_serial_##id(void)                                                 \
            {                                                                                                   \
                (serial_ptr)->rx_sb = (rx_sb_handle);                                                           \
                (serial_ptr)->tx_sb = (tx_sb_handle);                                                           \
                return ek_serial_register((serial_ptr), (name), (ops), (priv), (flags));                        \
            }                                                                                                   \
            EK_STATIC_ALLOC_REGISTER(dev_serial_##id, EK_STATIC_ALLOC_ORDER_DEV, _static_alloc_init_dev_serial_##id)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* (EKCFG_DEV == 1) && (EKCFG_STREAMBUF == 1) */

#endif /* EK_DEV_SERIAL_H */
