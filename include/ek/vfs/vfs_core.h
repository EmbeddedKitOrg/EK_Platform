/**
 * @file vfs_core.h
 * @brief VFS 核心接口：节点注册、路径查找与文件操作
 * @author N1netyNine99
 */

#ifndef EK_VFS_CORE_H
#define EK_VFS_CORE_H

#include "ek/conf_internal.h"

#if EKCFG_VFS == 1

#    include "vfs_type.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

#    define EK_VFS_STDIN  0
#    define EK_VFS_STDOUT 1
#    define EK_VFS_STDERR 2

/**
 * @brief 初始化 VFS 根节点
 * @note 由 EK_EXPORT_CORE 在 ek_export_init() 中自动调用
 */
void ek_vfs_init(void);

/**
 * @brief 查询剩余可用的 VFS 节点数量
 * @return 剩余节点数；VFS 未初始化时返回 -EINVAL
 */
int ek_vfs_node_avail(void);

/**
 * @brief 注册一个 VFS 节点
 * @param path 绝对路径，必须以 '/' 开头
 * @param type 节点类型：EK_VFS_DIR / EK_VFS_DEV / EK_VFS_MOUNT
 * @param ops 文件操作表：DEV/MOUNT 使用；DIR 忽略
 * @param priv 节点私有数据：DEV 为设备状态
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL 参数非法
 * @retval -ENOMEM 节点池已满
 * @retval -EEXIST 叶子节点已存在
 * @retval -ENOTDIR 中间路径不是目录
 * @note 注册多级路径时，缺失的中间目录会自动创建
 */
int ek_vfs_register(const char *path, uint8_t type, const void *ops, void *priv);

/**
 * @brief 注销一个 VFS 节点
 * @param path 绝对路径
 * @return 0 成功；负数 errno 失败
 * @retval -EINVAL VFS 未初始化或路径参数非法
 * @retval -EPERM 不能注销根节点
 * @retval -ENOENT 节点不存在
 * @retval -EBUSY 节点仍被打开
 * @retval -ENOTEMPTY 目录非空
 */
int ek_vfs_unregister(const char *path);

/**
 * @brief 以树形文本输出 VFS 结构
 * @param buf 输出缓冲区
 * @param size 缓冲区大小
 * @return 写入的字符数；参数非法返回 -EINVAL
 * @note 输出格式受 EKCFG_VFS_TREE_DUMP_UTF8 控制
 */
int ek_vfs_tree_dump(char *buf, size_t size);

/**
 * @brief 打开路径并返回文件描述符
 * @param path 绝对路径
 * @param flags O_RDONLY / O_WRONLY / O_RDWR，可与 O_* 标志按位或
 * @param ... O_CREAT 时传入 mode_t
 * @return 非负 fd；负数 errno 失败
 * @retval -EINVAL 参数非法
 * @retval -ENOENT 路径不存在且没有 O_CREAT
 * @retval -EISDIR 以写模式打开目录
 * @retval -EEXIST O_CREAT | O_EXCL 且节点已存在
 * @retval -EACCES O_TRUNC 与只读模式冲突
 * @retval -ENFILE 文件描述符表已满
 * @retval -ENOTSUP O_CREAT 或挂载点操作尚未实现
 * @note 当前 O_CREAT / O_TRUNC 尚未完整实现
 */
int ek_vfs_open(const char *path, int flags, ...);

/**
 * @brief 从 fd 读取数据
 * @param fd 文件描述符
 * @param buf 接收缓冲区
 * @param size 期望读取的字节数
 * @return 读取的字节数；0 表示 EOF；负数 errno 失败
 * @retval -EBADF fd 无效，或不是以可读模式打开
 * @retval -EISDIR fd 指向目录
 * @retval -ENOTSUP 节点没有 read 回调
 */
ssize_t ek_vfs_read(int fd, void *buf, size_t size);

/**
 * @brief 向 fd 写入数据
 * @param fd 文件描述符
 * @param buf 待写入缓冲区
 * @param size 期望写入的字节数
 * @return 写入的字节数；负数 errno 失败
 * @retval -EBADF fd 无效，或不是以可写模式打开
 * @retval -EISDIR fd 指向目录
 * @retval -ENOTSUP 节点没有 write 回调
 */
ssize_t ek_vfs_write(int fd, const void *buf, size_t size);

/**
 * @brief 调整 fd 的读写位置
 * @param fd 文件描述符
 * @param offset 偏移量，可正可负
 * @param whence SEEK_SET / SEEK_CUR / SEEK_END
 * @return 新的绝对位置；负数 errno 失败
 * @retval -EBADF fd 无效
 * @retval -ESPIPE 节点不支持 seek
 * @note 成功后会同步更新 vfs_file_t::offset
 */
ek_off_t ek_vfs_lseek(int fd, ek_off_t offset, int whence);

/**
 * @brief 设备控制
 * @param fd 文件描述符
 * @param request 设备相关请求码
 * @param arg 请求参数
 * @return 0 或驱动定义的非负值；负数 errno 失败
 * @retval -EBADF fd 无效
 * @retval -ENOTTY 节点没有 ioctl 回调
 */
int ek_vfs_ioctl(int fd, uint32_t request, void *arg);

/**
 * @brief 查询 fd 上的事件
 * @param fd 文件描述符
 * @param events 请求的事件位
 * @return revents 事件位；负数 errno 失败
 * @retval -EBADF fd 无效
 * @retval -EINVAL events 为 0
 * @retval -ENOTSUP 节点没有 poll 回调
 */
int ek_vfs_poll(int fd, uint32_t events);

/**
 * @brief 关闭 fd
 * @param fd 文件描述符
 * @return 0 成功；驱动 close 返回的错误码；-EBADF fd 无效
 * @note 无论驱动 close 是否失败，fd 都会被释放
 */
int ek_vfs_close(int fd);

/**
 * @brief 在指定偏移处读取数据（不修改 fd 当前读写偏移）
 * @param fd     文件描述符
 * @param buf    接收缓冲区
 * @param size   期望读取的字节数
 * @param offset 绝对起始偏移（须 >= 0）
 * @return 读取的字节数；0 表示 EOF；负数 errno 失败（-EBADF/-EINVAL/-EISDIR/-ESPIPE/-ENOTSUP）
 */
ssize_t ek_vfs_pread(int fd, void *buf, size_t size, ek_off_t offset);

/**
 * @brief 在指定偏移处写入数据（不修改 fd 当前读写偏移）
 * @param fd     文件描述符
 * @param buf    待写入缓冲区
 * @param size   期望写入的字节数
 * @param offset 绝对起始偏移（须 >= 0）
 * @return 写入的字节数；负数 errno 失败（-EBADF/-EINVAL/-EISDIR/-ESPIPE/-ENOTSUP）
 */
ssize_t ek_vfs_pwrite(int fd, const void *buf, size_t size, ek_off_t offset);

/**
 * @brief 查询 fd 当前的打开状态标志（O_*）
 * @param fd 文件描述符
 * @return 非负标志位掩码；-EBADF fd 无效
 */
int ek_vfs_get_flags(int fd);

/**
 * @brief 更新 fd 的可变状态标志（O_NONBLOCK / O_APPEND / O_SYNC，保留访问模式 O_ACCMODE）
 * @param fd    文件描述符
 * @param flags 新的状态标志位
 * @return 0 成功；-EBADF fd 无效
 */
int ek_vfs_set_flags(int fd, int flags);

/**
 * @brief 按绝对路径查询 VFS 节点状态
 * @param path 绝对路径
 * @param st   输出状态结构体指针
 * @return 0 成功；负数 errno 失败（-EINVAL/-ENOENT）
 */
int ek_vfs_stat(const char *path, ek_vfs_stat_t *st);

/**
 * @brief 按已打开的 fd 查询状态信息（对可寻址设备自动探测总大小）
 * @param fd 文件描述符
 * @param st 输出状态结构体指针
 * @return 0 成功；负数 errno 失败（-EINVAL/-EBADF）
 */
int ek_vfs_fstat(int fd, ek_vfs_stat_t *st);

/**
 * @brief 将指定路径的设备绑定到目标文件描述符槽位
 * @param target_fd 目标标准文件描述符，仅支持 0=EK_VFS_STDIN、1=EK_VFS_STDOUT、2=EK_VFS_STDERR
 * @param path 设备绝对路径，必须以 '/' 开头且不可为 NULL
 * @param flags 打开标志，如 O_RDONLY, O_WRONLY, O_NONBLOCK 等
 * @return 0 成功；负数 errno 失败（含驱动 open 回调返回的错误码）
 * @retval -EINVAL target_fd 不在 0..2 范围内
 * @retval -EBADF 目标 fd 槽位不可用（如 VFS 未初始化）
 * @retval -ENODEV 设备节点不存在或节点类型不是 EK_VFS_DEV
 * @note 若目标槽位此前已绑定设备，会先安全调用旧设备的 close 并递减其引用计数
 */
int ek_vfs_bind_fd(int target_fd, const char *path, int flags);

/**
 * @brief 将指定路径的设备绑定为标准输入 (stdin, fd 0)
 * @param path 设备绝对路径
 * @return 0 成功；负数 errno 失败
 * @note 默认以 O_RDONLY | O_NONBLOCK 模式打开
 */
__EK_STATIC_INLINE int ek_vfs_bind_stdin(const char *path)
{
    return ek_vfs_bind_fd(EK_VFS_STDIN, path, O_RDONLY | O_NONBLOCK);
}

/**
 * @brief 将指定路径的设备绑定为标准输出 (stdout, fd 1)
 * @param path 设备绝对路径
 * @return 0 成功；负数 errno 失败
 * @note 默认以 O_WRONLY 模式打开
 */
__EK_STATIC_INLINE int ek_vfs_bind_stdout(const char *path)
{
    return ek_vfs_bind_fd(EK_VFS_STDOUT, path, O_WRONLY);
}

/**
 * @brief 将指定路径的设备绑定为标准错误 (stderr, fd 2)
 * @param path 设备绝对路径
 * @return 0 成功；负数 errno 失败
 * @note 默认以 O_WRONLY 模式打开
 */
__EK_STATIC_INLINE int ek_vfs_bind_stderr(const char *path)
{
    return ek_vfs_bind_fd(EK_VFS_STDERR, path, O_WRONLY);
}

/**
 * @brief 将指定路径的设备同时绑定为标准输入、输出与错误 (stdin/stdout/stderr)
 * @param path 设备绝对路径（如 "/dev/uart0"）
 * @return 0 成功；负数 errno 失败
 * @note 适用于输入输出同源的控制台串口设备
 */
__EK_STATIC_INLINE int ek_vfs_bind_stdio(const char *path)
{
    int ret;
    if ((ret = ek_vfs_bind_stdin(path)) < 0) return ret;
    if ((ret = ek_vfs_bind_stdout(path)) < 0) return ret;
    return ek_vfs_bind_stderr(path);
}

#    ifdef __cplusplus
}
#    endif

#    if EKCFG_STATIC_ALLOC == 1
#        include "ek/mem/static_alloc.h"

#        if defined(__COUNTER__)
#            define _EK_VFS_UNIQUE_ID __COUNTER__
#        else
#            define _EK_VFS_UNIQUE_ID __LINE__
#        endif

/**
 * @brief 静态声明并自动注册一个 VFS 路径
 *
 * @param path 绝对路径，缺失的中间目录会自动创建
 * @param type 节点类型：EK_VFS_DIR / EK_VFS_DEV / EK_VFS_MOUNT
 * @param ops  节点操作表；DIR 可为 NULL
 * @param priv 节点私有数据
 *
 * @note 必须在 .c 文件作用域使用；内部用 __COUNTER__ 生成唯一符号，
 *       没有 __COUNTER__ 时退回 __LINE__，此时同一行只能出现一次。
 * @note 静态注册项的名称是生成的 vfs_path_<id>，不是路径字符串。
 */
#        define EK_DEFINE_VFS_PATH(path, type, ops, priv) \
            _EK_DEFINE_VFS_PATH_IMPL(_EK_VFS_UNIQUE_ID, path, type, ops, priv)
#        define _EK_DEFINE_VFS_PATH_IMPL(id, path, type, ops, priv) _EK_DEFINE_VFS_PATH_IMPL2(id, path, type, ops, priv)
#        define _EK_DEFINE_VFS_PATH_IMPL2(id, path, type, ops, priv)   \
            static int _static_alloc_init_vfs_path_##id(void)          \
            {                                                          \
                return ek_vfs_register((path), (type), (ops), (priv)); \
            }                                                          \
            EK_STATIC_ALLOC_REGISTER(vfs_path_##id, EK_STATIC_ALLOC_ORDER_VFS_PATH, _static_alloc_init_vfs_path_##id)

#    endif /* EKCFG_STATIC_ALLOC */

#endif // EKCFG_VFS == 1

#endif // EK_VFS_CORE_H
