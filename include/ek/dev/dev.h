/**
 * @file dev.h
 * @brief 通用设备对象模型与设备操作表定义
 * @author N1netyNine99
 */

#ifndef EK_DEV_H
#define EK_DEV_H

#include "ek/conf_internal.h"

#if EKCFG_DEV == 1

#    include "ek/core/def.h"
#    include "ek/container/list.h"

#    if defined(__has_include)
#        if __has_include(<fcntl.h>)
#            include <fcntl.h>
#        endif
#    endif

/* 没有 <fcntl.h> 或未启用 VFS 的裸机环境使用的最小打开标志兜底（数值与 vfs_type.h 保持一致）。 */
#    ifndef O_RDONLY
#        define O_RDONLY 0x0000 /**< 只读打开 */
#    endif
#    ifndef O_WRONLY
#        define O_WRONLY 0x0001 /**< 只写打开 */
#    endif
#    ifndef O_RDWR
#        define O_RDWR 0x0002 /**< 读写打开 */
#    endif
#    ifndef O_ACCMODE
#        define O_ACCMODE 0x0003 /**< 访问模式掩码：flags & O_ACCMODE */
#    endif
#    ifndef O_NONBLOCK
#        define O_NONBLOCK 0x0004 /**< 非阻塞模式 */
#    endif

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

#    ifdef __cplusplus
extern "C"
{
#    endif

/**
 * @brief 设备属性与运行状态标志
 */
#    define EK_DEV_FLAG_NONE        (0U) /**< 默认：允许在启用 EKCFG_VFS 时自动挂载到 /dev/<name> */
#    define EK_DEV_FLAG_NO_VFS      (1U << 0) /**< 不自动挂载到 VFS，仅保留在 dev 子系统内按名查找 */
#    define EK_DEV_FLAG_REGISTERED  (1U << 1) /**< 内部标志：已挂入全局设备链表 */
#    define EK_DEV_FLAG_VFS_MOUNTED (1U << 2) /**< 内部标志：已挂载到 VFS，注销时同步卸载 */

typedef struct ek_dev_ops ek_dev_ops_t;
typedef struct ek_dev ek_dev_t;

/**
 * @brief 通用设备操作表
 * @note 各回调均可选；未实现时由上层分发返回对应错误码（-ENOTSUP / -ESPIPE / -ENOTTY）。
 * @note 回调签名与 ek_vfs_ops_t 对齐，开启 EKCFG_VFS 时可零分配桥接到 VFS。
 */
struct ek_dev_ops
{
    /**
     * @brief 打开设备
     * @param dev   设备对象指针
     * @param flags 打开标志（如 O_RDONLY / O_WRONLY / O_RDWR / O_NONBLOCK）
     * @return 0 成功；负数 errno 失败
     */
    int (*open)(ek_dev_t *dev, int flags);

    /**
     * @brief 从设备读取数据
     * @param dev    设备对象指针
     * @param buf    接收缓冲区
     * @param count  期望读取的字节数
     * @param offset 输入输出：当前读写位置（流式设备可忽略或允许为 NULL；随机访问设备成功后推进）
     * @param flags  本次操作标志（如 O_NONBLOCK）
     * @return 实际读取字节数；0 表示 EOF；负数 errno 失败
     */
    ssize_t (*read)(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset, int flags);

    /**
     * @brief 向设备写入数据
     * @param dev    设备对象指针
     * @param buf    待写入缓冲区
     * @param count  期望写入的字节数
     * @param offset 输入输出：当前读写位置（流式设备可忽略或允许为 NULL；随机访问设备成功后推进）
     * @param flags  本次操作标志（如 O_NONBLOCK）
     * @return 实际写入字节数；负数 errno 失败
     */
    ssize_t (*write)(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset, int flags);

    /**
     * @brief 调整读写位置
     * @param dev     设备对象指针
     * @param offset  偏移量
     * @param whence  SEEK_SET / SEEK_CUR / SEEK_END
     * @param current 输入输出：当前读写位置；SEEK_CUR 使用它，成功后更新
     * @return 新的绝对位置；负数 errno 失败
     */
    ek_off_t (*lseek)(ek_dev_t *dev, ek_off_t offset, int whence, ek_off_t *current);

    /**
     * @brief 设备控制
     * @param dev     设备对象指针
     * @param request 设备相关控制请求码
     * @param arg     请求参数
     * @return 0 或驱动定义非负值；负数 errno 失败
     */
    int (*ioctl)(ek_dev_t *dev, uint32_t request, void *arg);

    /**
     * @brief 查询设备就绪事件
     * @param dev    设备对象指针
     * @param events 请求的事件位
     * @return revents 事件位；负数 errno 失败
     */
    int (*poll)(ek_dev_t *dev, uint32_t events);

    /**
     * @brief 关闭设备
     * @param dev 设备对象指针
     * @return 0 成功；负数 errno 失败
     */
    int (*close)(ek_dev_t *dev);

    /**
     * @brief 销毁设备
     * @param dev 设备对象指针
     * @return 0 成功；负数 errno 失败
     * @note 在 ek_dev_unregister() 中调用
     */
    int (*destroy)(ek_dev_t *dev);
};

/**
 * @brief 通用设备对象基类
 * @note 由具体驱动结构体按需嵌入或持有，生命周期须覆盖整个注册期间；
 *       总线从机信息（如 SPI/I2C）不放在本结构中，由具体驱动自行组合。
 */
struct ek_dev
{
    ek_list_node_t node; /**< 侵入式链表节点，挂入 dev.c 全局设备链表 */
    const char *name; /**< 设备名（单段，不含 '/'，如 "flash0"；须在注册期间保持有效） */
    const ek_dev_ops_t *ops; /**< 设备操作表，注册时不可为 NULL */
    void *priv; /**< 驱动私有上下文（也可用 EK_CONTAINER_OF 从 dev 反推外层驱动结构） */
    uint16_t flags; /**< 属性与内部状态标志，见 EK_DEV_FLAG_* */
    uint16_t ref_count; /**< 当前打开引用计数；非 0 时注销返回 -EBUSY */
};

/**
 * @brief 注册一个设备到全局设备链表
 * @param dev   设备对象，由调用方持有，生命周期须覆盖整个注册期间
 * @param name  设备名（单段，不含 '/'，如 "flash0"；须在注册期间保持有效）
 * @param ops   设备操作表，不可为 NULL
 * @param priv  驱动私有上下文，可为 NULL
 * @param flags 设备属性标志，见 EK_DEV_FLAG_*（如 EK_DEV_FLAG_NONE / EK_DEV_FLAG_NO_VFS）
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法、设备名包含 '/'，或设备已处于注册状态
 * @retval -EEXIST 同名设备已存在
 * @retval -ENAMETOOLONG 开启 VFS 时拼接 "/dev/<name>" 超过路径缓冲上限
 * @retval -ENOMEM 开启 VFS 时节点池已满（会自动回滚设备链表注册）
 * @note 开启 EKCFG_VFS == 1 且未设置 EK_DEV_FLAG_NO_VFS 时，会自动挂载到 "/dev/<name>"。
 */
int ek_dev_register(ek_dev_t *dev, const char *name, const ek_dev_ops_t *ops, void *priv, uint16_t flags);

/**
 * @brief 注销一个已注册设备
 * @param dev 设备对象指针
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法或设备未注册
 * @retval -EBUSY  设备仍处于打开状态（ref_count > 0）
 * @note 先调用 ops->destroy(dev)，成功后卸载 VFS 节点（若已挂载）并移出设备链表。
 */
int ek_dev_unregister(ek_dev_t *dev);

/**
 * @brief 按设备名查找已注册设备
 * @param name 设备名（单段，不含 '/'，如 "flash0"）
 * @return 找到的设备对象指针；未找到或参数非法返回 NULL
 */
ek_dev_t *ek_dev_find(const char *name);

/**
 * @brief 遍历所有已注册设备
 * @param cb   遍历回调；返回 0 继续遍历，返回非 0 提前终止并透传该返回值
 * @param user 透传给回调的用户上下文指针
 * @return 0 完整遍历结束；回调提前终止时返回回调值；cb 为 NULL 返回 -EINVAL
 */
int ek_dev_foreach(int (*cb)(ek_dev_t *dev, void *user), void *user);

/**
 * @brief 打开设备（未启用 VFS 时同步递增引用计数）
 * @param dev   设备对象指针
 * @param flags 打开标志（O_RDONLY / O_WRONLY / O_RDWR / O_NONBLOCK 等）
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL    参数非法或设备未注册
 * @retval -EOVERFLOW 未启用 VFS 时引用计数达到 UINT16_MAX 上限
 */
int ek_dev_open(ek_dev_t *dev, int flags);

/**
 * @brief 从设备读取数据
 * @param dev    设备对象指针
 * @param buf    接收缓冲区
 * @param count  期望读取的字节数
 * @param offset 当前读写偏移（可为 NULL；由驱动按实际读取字节数推进）
 * @param flags  本次读取标志（如 O_NONBLOCK）
 * @return 实际读取字节数；0 表示 EOF；负数 errno 失败
 * @retval -EINVAL  参数非法或设备未注册
 * @retval -ENOTSUP 设备未实现 read 回调
 */
ssize_t ek_dev_read(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset, int flags);

/**
 * @brief 向设备写入数据
 * @param dev    设备对象指针
 * @param buf    待写入缓冲区
 * @param count  期望写入的字节数
 * @param offset 当前读写偏移（可为 NULL；由驱动按实际写入字节数推进）
 * @param flags  本次写入标志（如 O_NONBLOCK）
 * @return 实际写入字节数；负数 errno 失败
 * @retval -EINVAL  参数非法或设备未注册
 * @retval -ENOTSUP 设备未实现 write 回调
 */
ssize_t ek_dev_write(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset, int flags);

/**
 * @brief 调整设备读写位置
 * @param dev     设备对象指针
 * @param offset  偏移量
 * @param whence  SEEK_SET / SEEK_CUR / SEEK_END
 * @param current 输入输出：当前读写位置，成功后更新
 * @return 新的绝对位置；负数 errno 失败
 * @retval -EINVAL 参数非法或设备未注册
 * @retval -ESPIPE 设备不支持 lseek
 */
ek_off_t ek_dev_lseek(ek_dev_t *dev, ek_off_t offset, int whence, ek_off_t *current);

/**
 * @brief 执行设备控制命令
 * @param dev     设备对象指针
 * @param request 设备相关控制请求码
 * @param arg     请求参数
 * @return 0 或驱动定义非负值；负数 errno 失败
 * @retval -EINVAL 参数非法或设备未注册
 * @retval -ENOTTY 设备不支持 ioctl
 */
int ek_dev_ioctl(ek_dev_t *dev, uint32_t request, void *arg);

/**
 * @brief 查询设备就绪事件
 * @param dev    设备对象指针
 * @param events 请求的事件位（不可为 0）
 * @return revents 事件位；负数 errno 失败
 * @retval -EINVAL  参数非法、设备未注册或 events 为 0
 * @retval -ENOTSUP 设备不支持 poll
 */
int ek_dev_poll(ek_dev_t *dev, uint32_t events);

/**
 * @brief 关闭设备（未启用 VFS 时同步递减引用计数）
 * @param dev 设备对象指针
 * @return 0 成功；驱动 close 返回的负数 errno；-EINVAL 参数非法或设备未注册
 * @note 未启用 VFS 时，无论驱动 close 是否返回错误，只要 ref_count > 0 都会递减引用计数。
 */
int ek_dev_close(ek_dev_t *dev);

#    ifdef __cplusplus
}
#    endif

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

#        if defined(__COUNTER__)
#            define _EK_DEV_UNIQUE_ID __COUNTER__
#        else
#            define _EK_DEV_UNIQUE_ID __LINE__
#        endif

/**
 * @brief 静态声明一个独立设备对象并自动注册
 *
 * @param handle 同一翻译单元内唯一的设备对象变量名（static ek_dev_t）
 * @param name   设备名（单段，不含 '/'）
 * @param ops    设备操作表
 * @param priv   驱动私有上下文
 * @param flags  设备属性标志（如 EK_DEV_FLAG_NONE / EK_DEV_FLAG_NO_VFS）
 *
 * @note 必须在 .c 文件作用域使用；注册在 EK_STATIC_ALLOC_ORDER_DEV 阶段自动执行，
 *       此时 VFS 根节点已就绪。
 */
#        define EK_DEFINE_DEV(handle, name, ops, priv, flags)                      \
            static ek_dev_t handle;                                                \
            static int _static_alloc_init_##handle(void)                           \
            {                                                                      \
                return ek_dev_register(&(handle), (name), (ops), (priv), (flags)); \
            }                                                                      \
            EK_STATIC_ALLOC_REGISTER(handle, EK_STATIC_ALLOC_ORDER_DEV, _static_alloc_init_##handle)

/**
 * @brief 自动注册一个已嵌入驱动结构体的设备对象
 *
 * @param dev_ptr 已存在的 ek_dev_t 对象指针（如 &s_flash0.dev）
 * @param name    设备名（单段，不含 '/'）
 * @param ops     设备操作表
 * @param priv    驱动私有上下文
 * @param flags   设备属性标志（如 EK_DEV_FLAG_NONE / EK_DEV_FLAG_NO_VFS）
 *
 * @note 必须在 .c 文件作用域使用；内部用 __COUNTER__ 生成唯一符号，
 *       没有 __COUNTER__ 时退回 __LINE__，此时同一行只能出现一次。
 */
#        define EK_DEFINE_DEV_BIND(dev_ptr, name, ops, priv, flags) \
            _EK_DEFINE_DEV_BIND_IMPL(_EK_DEV_UNIQUE_ID, dev_ptr, name, ops, priv, flags)
#        define _EK_DEFINE_DEV_BIND_IMPL(id, dev_ptr, name, ops, priv, flags) \
            _EK_DEFINE_DEV_BIND_IMPL2(id, dev_ptr, name, ops, priv, flags)
#        define _EK_DEFINE_DEV_BIND_IMPL2(id, dev_ptr, name, ops, priv, flags)     \
            static int _static_alloc_init_dev_bind_##id(void)                      \
            {                                                                      \
                return ek_dev_register((dev_ptr), (name), (ops), (priv), (flags)); \
            }                                                                      \
            EK_STATIC_ALLOC_REGISTER(dev_bind_##id, EK_STATIC_ALLOC_ORDER_DEV, _static_alloc_init_dev_bind_##id)

#    endif /* EKCFG_STATIC_ALLOC == 1 */

#endif /* EKCFG_DEV == 1 */

#endif // EK_DEV_H
