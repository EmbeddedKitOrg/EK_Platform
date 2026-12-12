/**
 * @file serial.h
 * @brief 通用串口字符流设备抽象（参考 Linux serial_core 分层）
 * @author N1netyNine99
 */

#ifndef EK_DEV_SERIAL_H
#define EK_DEV_SERIAL_H

#include "ek/conf_internal.h"

#if EKCFG_DEV == 1

#    include "ek/dev/dev.h"

#    if defined(__has_include)
#        if __has_include(<poll.h>)
#            include <poll.h>
#        endif
#    endif

#    ifndef POLLIN
#        define POLLIN (0x0001U) /**< 有可读数据 */
#    endif
#    ifndef POLLOUT
#        define POLLOUT (0x0004U) /**< 可写入数据 */
#    endif
#    ifndef POLLERR
#        define POLLERR (0x0008U) /**< 设备错误 */
#    endif

#    ifndef EKCFG_DEV_SERIAL_SPSC_RINGBUF
#        define EKCFG_DEV_SERIAL_SPSC_RINGBUF (0) /**< 1=内置 SPSC 无锁环形缓冲区收发；0=收发缓冲交由用户实现 */
#    endif
#    if (EKCFG_DEV_SERIAL_SPSC_RINGBUF != 0) && (EKCFG_DEV_SERIAL_SPSC_RINGBUF != 1)
#        error "EKCFG_DEV_SERIAL_SPSC_RINGBUF must be 0 or 1"
#    endif
#    if (EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1) && (EKCFG_RINGBUF_SPSC != 1)
#        error "EKCFG_DEV_SERIAL_SPSC_RINGBUF=1 requires EKCFG_RINGBUF_SPSC=1"
#    endif

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
#        include "ek/container/ringbuf.h"
#        if EKCFG_RTOS == 1
#            include "ek/os/mutex.h"
#            include "ek/os/sem.h"
#        endif
#    endif

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 串口标准 ioctl 控制命令
 */
#    define EK_SERIAL_IOCTL_BASE      (0x5300U)
#    define EK_SERIAL_IOCTL_GET_CFG   (EK_SERIAL_IOCTL_BASE + 1U) /**< 获取串口参数，arg: ek_serial_cfg_t * */
#    define EK_SERIAL_IOCTL_SET_CFG   (EK_SERIAL_IOCTL_BASE + 2U) /**< 设置串口参数，arg: const ek_serial_cfg_t * */
#    define EK_SERIAL_IOCTL_FLUSH_RX  (EK_SERIAL_IOCTL_BASE + 3U) /**< 清空接收缓存，arg: NULL */
#    define EK_SERIAL_IOCTL_DRAIN_TX  (EK_SERIAL_IOCTL_BASE + 4U) /**< 等待发送缓存与硬件移位寄存器排空，arg: NULL */
#    define EK_SERIAL_IOCTL_GET_STATS (EK_SERIAL_IOCTL_BASE + 5U) /**< 获取收发与错误统计，arg: ek_serial_stats_t * */
#    define EK_SERIAL_IOCTL_SET_RX_TO \
        (EK_SERIAL_IOCTL_BASE + 6U) /**< 设置阻塞读超时（RTOS 有效），arg: const int64_t * */
#    define EK_SERIAL_IOCTL_SET_TX_TO \
        (EK_SERIAL_IOCTL_BASE + 7U) /**< 设置阻塞写超时（RTOS 有效），arg: const int64_t * */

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
typedef struct ek_serial_stats ek_serial_stats_t;
typedef struct ek_serial_ops ek_serial_ops_t;
typedef struct ek_serial ek_serial_t;

/**
 * @brief 串口通信参数（对应 Linux termios 的精简子集）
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
 * @brief 串口运行统计（对应 Linux struct uart_icount）
 */
struct ek_serial_stats
{
    uint32_t rx_bytes; /**< 累计接收字节数 */
    uint32_t tx_bytes; /**< 累计发送字节数 */
    uint32_t rx_overrun; /**< 软件接收缓存满导致的丢字节数 */
    uint32_t frame_err; /**< 硬件帧错误计数（FE） */
    uint32_t parity_err; /**< 硬件校验错误计数（PE） */
    uint32_t hw_overrun; /**< 硬件接收溢出计数（ORE） */
};

/**
 * @brief 串口底层硬件操作表（参考 Linux struct uart_ops，由 BSP 实现）
 */
struct ek_serial_ops
{
    /**
     * @brief 配置串口硬件参数（可选，对应 Linux set_termios）
     * @param serial 串口对象指针
     * @param cfg    目标串口配置
     * @return 0 成功；负数 errno 失败
     */
    int (*configure)(ek_serial_t *serial, const ek_serial_cfg_t *cfg);

    /**
     * @brief 首次打开时启动硬件收发与中断（可选，对应 Linux startup）
     * @param serial 串口对象指针
     * @return 0 成功；负数 errno 失败
     * @note 仅在 open_count 从 0 变为 1 时调用。
     */
    int (*startup)(ek_serial_t *serial);

    /**
     * @brief 最后一次关闭时关闭硬件中断（可选，对应 Linux shutdown）
     * @param serial 串口对象指针
     * @note 仅在 open_count 从 1 变为 0 时调用。
     */
    void (*shutdown)(ek_serial_t *serial);

    /**
     * @brief 启动硬件发送（使能 TBE/TXE 中断或触发 DMA，对应 Linux start_tx）
     * @param serial 串口对象指针
     * @note 在 EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1 且配置了 tx_rb/tx_buf 时必选。
     */
    void (*start_tx)(ek_serial_t *serial);

    /**
     * @brief 停止硬件发送（关闭 TBE/TXE 中断或中止 DMA，可选，对应 Linux stop_tx）
     * @param serial 串口对象指针
     */
    void (*stop_tx)(ek_serial_t *serial);

    /**
     * @brief 停止硬件接收（可选，对应 Linux stop_rx）
     * @param serial 串口对象指针
     */
    void (*stop_rx)(ek_serial_t *serial);

    /**
     * @brief 查询硬件发送缓冲与移位寄存器是否已空（可选，对应 Linux tx_empty）
     * @param serial 串口对象指针
     * @return true 已空；false 仍在发送
     */
    bool (*tx_empty)(ek_serial_t *serial);

    /**
     * @brief 轮询发送单字节（可选，对应 Linux poll_put_char）
     * @param serial   串口对象指针
     * @param ch       待发送字节
     * @param nonblock true 表示非阻塞（发送寄存器满时应立即返回 -EAGAIN）
     * @return >= 0 成功；负数 errno 失败（如非阻塞未就绪返回 -EAGAIN）
     * @note SPSC 模式下未配置 tx_rb/tx_buf 时作为发送兜底；非 SPSC 模式下 write == NULL 时作为兜底。
     */
    int (*putc)(ek_serial_t *serial, uint8_t ch, bool nonblock);

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF != 1
    /**
     * @brief 轮询接收单字节（可选，对应 Linux poll_get_char）
     * @param serial 串口对象指针
     * @return 0..255 收到的字节；无数据返回 -EAGAIN；其他负数 errno 失败
     * @note 非 SPSC 模式下当 read == NULL 时作为读取兜底。
     */
    int (*getc)(ek_serial_t *serial);

    /**
     * @brief 用户自定义读取实现（可选，未提供时退回 getc 轮询）
     * @param serial   串口对象指针
     * @param buf      接收缓冲区
     * @param count    期望读取字节数
     * @param nonblock true 表示非阻塞读取
     * @return 实际读取字节数；负数 errno 失败
     */
    ssize_t (*read)(ek_serial_t *serial, void *buf, size_t count, bool nonblock);

    /**
     * @brief 用户自定义写入实现（可选，未提供时退回 putc 轮询）
     * @param serial   串口对象指针
     * @param buf      待写入缓冲区
     * @param count    期望写入字节数
     * @param nonblock true 表示非阻塞写入
     * @return 实际写入字节数；负数 errno 失败
     */
    ssize_t (*write)(ek_serial_t *serial, const void *buf, size_t count, bool nonblock);

    /**
     * @brief 用户自定义事件就绪查询（可选）
     * @param serial 串口对象指针
     * @param events 请求的事件位（POLLIN / POLLOUT 等）
     * @return revents 事件位；负数 errno 失败
     */
    int (*poll)(ek_serial_t *serial, uint32_t events);

    /**
     * @brief 清空用户自管接收缓存（可选，由 EK_SERIAL_IOCTL_FLUSH_RX 调用）
     * @param serial 串口对象指针
     * @return 0 成功；负数 errno 失败
     */
    int (*flush_rx)(ek_serial_t *serial);
#    endif /* EKCFG_DEV_SERIAL_SPSC_RINGBUF != 1 */

    /**
     * @brief 驱动自定义 ioctl 扩展（可选，未识别的标准命令会透传到此处）
     * @param serial  串口对象指针
     * @param request 控制命令码
     * @param arg     命令参数
     * @return 0 或驱动定义非负值；负数 errno 失败
     */
    int (*ioctl)(ek_serial_t *serial, uint32_t request, void *arg);

    /**
     * @brief 注销串口时的底层清理回调（可选）
     * @param serial 串口对象指针
     * @return 0 成功；负数 errno 失败
     */
    int (*destroy)(ek_serial_t *serial);
};

/**
 * @brief 串口设备对象（参考 Linux struct uart_port，静态分配并嵌入 ek_dev_t）
 *
 * 调用方静态定义并填写前半段配置字段（name、ops、cfg、priv、flags 及可选的 SPSC 缓冲区），
 * 再调用 ek_serial_register(&serial) 完成注册；生命周期须覆盖整个注册期间。
 */
struct ek_serial
{
    /* ---- 静态配置字段（调用方在注册前填写） ---- */
    const char *name; /**< 设备名（单段，不含 '/'，如 "uart0"） */
    const ek_serial_ops_t *ops; /**< 底层硬件操作表，不可为 NULL */
    void *priv; /**< BSP 私有上下文（如外设基地址、IRQ 号等） */
    ek_serial_cfg_t cfg; /**< 串口配置（baudrate 为 0 时注册自动采用 EK_SERIAL_CFG_DEFAULT） */
    uint16_t flags; /**< 设备属性标志，见 EK_DEV_FLAG_* */

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
    ek_ringbuf_spsc_t *rx_rb; /**< 接收 SPSC 句柄（可直接绑定已有句柄，或留 NULL 由 rx_buf 自动静态创建） */
    ek_ringbuf_spsc_t *tx_rb; /**< 发送 SPSC 句柄（留 NULL 且未提供 tx_buf 时退回 ops->putc） */
    void *rx_buf; /**< 可选：静态 RX 存储区（由 EK_RINGBUF_SPSC_STATIC_BUF 声明） */
    size_t rx_buf_size; /**< rx_buf 字节数（sizeof(rx_buf)） */
    void *tx_buf; /**< 可选：静态 TX 存储区（由 EK_RINGBUF_SPSC_STATIC_BUF 声明） */
    size_t tx_buf_size; /**< tx_buf 字节数（sizeof(tx_buf)） */
#    endif

    /* ---- 内部运行状态（由 serial 核心维护，静态零初始化即可） ---- */
    ek_dev_t dev; /**< 通用设备基类（自动挂入全局设备链表及可选 /dev/<name>） */
    ek_serial_stats_t stats; /**< 运行与错误统计 */
    uint16_t open_count; /**< 打开引用计数，用于驱动 0->1 startup 与 1->0 shutdown */

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
    bool rx_rb_owned; /**< true 表示 rx_rb 由 ek_serial_register 从 rx_buf 创建，注销时自动销毁 */
    bool tx_rb_owned; /**< true 表示 tx_rb 由 ek_serial_register 从 tx_buf 创建，注销时自动销毁 */
#        if EKCFG_RTOS == 1
    ek_os_sem_t *rx_sem; /**< 接收数据就绪信号量（ISR 唤醒读线程） */
    ek_os_sem_t *tx_sem; /**< 发送空间就绪信号量（ISR 唤醒写线程） */
    ek_os_mutex_t *rx_lock; /**< 多线程读序列化锁，保证 rx_rb 严格单消费者 */
    ek_os_mutex_t *tx_lock; /**< 多线程写序列化锁，保证 tx_rb 严格单生产者且输出不交错 */
    int64_t rx_timeout; /**< 阻塞读超时（内核时基计数，默认 EK_OS_FOREVER） */
    int64_t tx_timeout; /**< 阻塞写超时（内核时基计数，默认 EK_OS_FOREVER） */
    EK_OS_SEM_STATIC_BUF(rx_sem_buf); /**< 静态 rx_sem 存储区 */
    EK_OS_SEM_STATIC_BUF(tx_sem_buf); /**< 静态 tx_sem 存储区 */
    EK_OS_MUTEX_STATIC_BUF(rx_lock_buf); /**< 静态 rx_lock 存储区 */
    EK_OS_MUTEX_STATIC_BUF(tx_lock_buf); /**< 静态 tx_lock 存储区 */
#        endif
#    endif
};

/**
 * @brief 注册一个静态串口设备（对应 Linux uart_add_one_port）
 * @param serial 已填写配置字段的静态串口对象指针
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法、配置非法或设备已处于注册状态
 * @retval -EEXIST 同名设备已存在
 * @retval -ENOMEM 静态同步对象或 VFS 节点池初始化失败
 * @note 内部根据 EKCFG_DEV_SERIAL_SPSC_RINGBUF 自动完成 SPSC 环形缓冲区与同步原语初始化。
 */
int ek_serial_register(ek_serial_t *serial);

/**
 * @brief 注销一个串口设备（对应 Linux uart_remove_one_port）
 * @param serial 串口对象指针
 * @return 0 成功；负数 errno 失败（仍被打开时返回 -EBUSY）
 */
int ek_serial_unregister(ek_serial_t *serial);

/**
 * @brief 按设备名查找串口设备
 * @param name 设备名（单段，不含 '/'）
 * @return 找到的串口对象指针；未找到或非串口设备返回 NULL
 */
ek_serial_t *ek_serial_find(const char *name);

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
/**
 * @brief 中断侧向串口 RX 环形缓冲区喂入一段数据（对应 Linux tty_insert_flip_string）
 * @param serial 串口对象指针
 * @param data   收到的数据指针
 * @param len    字节数
 * @return 实际写入 rx_rb 的字节数（满时丢弃并递增 stats.rx_overrun）
 * @note ISR 安全；RTOS 运行时自动以 0/1 边沿唤醒阻塞读线程。
 */
size_t ek_serial_rx_push_isr(ek_serial_t *serial, const uint8_t *data, size_t len);

/**
 * @brief 中断侧向串口 RX 环形缓冲区喂入单字节
 * @param serial 串口对象指针
 * @param ch     收到的字节
 * @return 1 写入成功；0 缓冲区满被丢弃或参数无效
 */
__EK_STATIC_INLINE size_t ek_serial_rx_push_byte_isr(ek_serial_t *serial, uint8_t ch)
{
    return ek_serial_rx_push_isr(serial, &ch, 1U);
}

/**
 * @brief 中断侧从串口 TX 环形缓冲区弹出下一待发送字节（对应 Linux uart_write_wakeup 侧消费）
 * @param serial 串口对象指针
 * @param ch     输出：待发送字节
 * @return 0 弹出成功；-ENODATA 发送缓存已空（ISR 应关闭 TBE/TXE 中断）；-EINVAL 参数无效
 * @note ISR 安全；RTOS 运行时自动唤醒阻塞写线程或 DRAIN_TX 等待者。
 */
int ek_serial_tx_pop_isr(ek_serial_t *serial, uint8_t *ch);
#    endif /* EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1 */

/**
 * @brief 中断侧上报硬件接收错误计数（可选，对应 Linux port->icount 错误累加）
 * @param serial     串口对象指针
 * @param frame_err  是否发生帧错误（FE）
 * @param parity_err 是否发生校验错误（PE）
 * @param hw_overrun 是否发生硬件溢出（ORE）
 */
__EK_STATIC_INLINE void ek_serial_report_err_isr(ek_serial_t *serial, bool frame_err, bool parity_err, bool hw_overrun)
{
    if (!serial) return;
    if (frame_err) serial->stats.frame_err++;
    if (parity_err) serial->stats.parity_err++;
    if (hw_overrun) serial->stats.hw_overrun++;
}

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
 * @brief 自动注册一个已静态声明的串口设备对象
 * @param serial_ptr 已存在的 ek_serial_t 对象指针（如 &s_uart0）
 */
#        define EK_DEFINE_DEV_SERIAL(serial_ptr)           _EK_DEFINE_DEV_SERIAL_IMPL(_EK_SERIAL_UNIQUE_ID, serial_ptr)
#        define _EK_DEFINE_DEV_SERIAL_IMPL(id, serial_ptr) _EK_DEFINE_DEV_SERIAL_IMPL2(id, serial_ptr)
#        define _EK_DEFINE_DEV_SERIAL_IMPL2(id, serial_ptr)     \
            static int _static_alloc_init_dev_serial_##id(void) \
            {                                                   \
                return ek_serial_register((serial_ptr));        \
            }                                                   \
            EK_STATIC_ALLOC_REGISTER(dev_serial_##id, EK_STATIC_ALLOC_ORDER_DEV, _static_alloc_init_dev_serial_##id)
#    endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* EKCFG_DEV == 1 */

#endif /* EK_DEV_SERIAL_H */
