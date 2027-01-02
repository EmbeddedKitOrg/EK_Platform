/**
 * @file ek_conf.h 模板
 *
 * 使用方法:
 *   1. 将此文件复制到你的项目 include 路径中，命名为 ek_conf.h
 *   2. 按需修改各宏的值（不修改的宏自动取默认值）
 *   3. 确保 ek_conf.h 能被编译器找到（两种方式，详见 README）：
 *      - CMake 传参：cmake -DEK_CONF_PATH="Core/Inc/ek_conf.h"
 *      - include 路径：把存放本文件的目录加给 ek_utils 对象库
 *        （target_include_directories(ek_utils PUBLIC Core/Inc)）；
 *        注意仅给主 target 设 PRIVATE 不会传播给子项目 ek_utils。
 */

#ifndef EK_CONF_H
#define EK_CONF_H

/* ========================================================================
 * 平台 / 运行环境
 * ======================================================================== */

#define EKCFG_MINIMAL (0) /**< 极简预设 (1=所有可选模块默认关闭，按需显式开启) */
/* EKCFG_PICOLIBC / EKCFG_NEWLIB 由 CMake 的 PICOLIBC 选项派生。
 * 裸机 newlib 需要 syscall port 时，在项目 ek_conf.h 中定义 EKCFG_NEWLIB 1。 */
#define EKCFG_IO_LWPRTF (1) /**< IO 是否使用 lwprintf (1=使用, 0=不使用) */
/* #define EKCFG_IO_CONSOLE_PATH "/dev/uart0" */ /**< 默认控制台 VFS 设备路径（开启 VFS 时自动绑定 stdio） */
#define EKCFG_STATIC_ALLOC (1) /**< 是否启用 EK_DEFINE_* 静态对象注册 (1=使用, 0=不使用);静态初始化函数始终可用 */

/* ========================================================================
 * Arch 架构模块
 * ======================================================================== */

#define EKCFG_ARCH (1) /**< 硬件架构抽象层 */
#if EKCFG_ARCH == 1
#    define EKCFG_ARCH_RAM_VECTOR \
        (1) /**< Cortex-M 向量表模式 (1=VTOR 重定向至 SRAM 0=保留在 Flash 并用 IPSR 查表分发) */
/* ARM 目标必须配置外部 IRQ 数量（IRQ0..N-1）。
 * 通用启动文件按此生成向量表，该宏会由汇编器直接求值，
 * 必须写成 (91) 这类纯整数表达式，不要加 U 后缀。 */
#    define EKCFG_ARCH_IRQ_COUNT /**< ARM 外部 IRQ 数量，通用启动文件按此生成向量表 */
#endif

/* ========================================================================
 * Export 自动初始化模块
 * ======================================================================== */

#define EKCFG_EXPORT (1) /**< 自动初始化机制 */

/* ========================================================================
 * Err 错误名查询表
 * ======================================================================== */

#define EKCFG_ERR_NAME (1) /**< 错误名查询表 ek_errname() (1=启用, 0=裁剪返回空串) */

/* ========================================================================
 * Assert 断言模块
 * ======================================================================== */

#define EKCFG_ASSERT (1) /**< 断言模块（删去则跟随 Debug/Release 自动开关） */
#if EKCFG_ASSERT == 1
#    define EKCFG_ASSERT_TINY (1) /**< 使用轻量级断言模式（删去则 Debug=0 / Release=1） */
#    define EKCFG_ASSERT_LOG  (1) /**< 断言失败时输出日志（删去则跟随 Debug/Release） */
#endif

/* ========================================================================
 * Log 日志模块
 * ======================================================================== */

#define EKCFG_LOG (1) /**< 日志模块 */
#if EKCFG_LOG == 1
#    define EKCFG_LOG_DEBUG    (1) /**< 启用 DEBUG 级别日志（删去则跟随 Debug/Release） */
#    define EKCFG_LOG_COLOR    (0) /**< 启用 ANSI 彩色日志 */
#    define EKCFG_LOG_BUF_SIZE (128) /**< 日志缓冲区大小（字节） */
#endif

/* ========================================================================
 * Heap 内存堆模块
 * ======================================================================== */

#define EKCFG_HEAP_TLSF (1) /**< 内存堆使用 TLSF 分配器 (1=TLSF, 0=自定义) */
#if EKCFG_HEAP_TLSF == 1
#    define EKCFG_HEAP_SECTION ".heap" /**< 堆内存所在链接器段 (如 ".tcmram") */
#    define EKCFG_HEAP_SIZE    (4 * 1024) /**< 默认内存堆大小（字节），TLSF 索引参数在初始化时按堆大小自动计算 */
#endif
#define EKCFG_SLAB  (0) /**< 固定块大小分配器 (slab) */
#define EKCFG_ARENA (0) /**< 线性区域分配器 (arena) */

/* ========================================================================
 * 容器与工具模块
 * ======================================================================== */

#define EKCFG_STR          (0) /**< 动态字符串 */
#define EKCFG_STR_VIEW     (0) /**< 字符视图 */
#define EKCFG_LIST         (0) /**< 双向循环链表 */
#define EKCFG_VEC          (0) /**< 动态数组 */
#define EKCFG_RINGBUF      (0) /**< 通用环形缓冲区 */
#define EKCFG_RINGBUF_SPSC (0) /**< SPSC 无锁环形缓冲区 */
#define EKCFG_STREAMBUF    (0) /**< 无锁 SPSC 字节流环形缓冲区 */
#define EKCFG_STACK        (0) /**< 通用栈 */
#define EKCFG_BITSTREAM    (0) /**< 比特流读写 */
#define EKCFG_SNAPSHOT     (0) /**< 快照 */
#define EKCFG_SHARED_PTR   (0) /**< 共享指针 */

/* ========================================================================
 * Evoke 事件调度器
 * ======================================================================== */

#define EKCFG_EVOKE (0) /**< 事件驱动调度器 (依赖 LIST / RINGBUF_SPSC，与 RTOS 互斥) */
#if EKCFG_EVOKE == 1
#    define EKCFG_EVOKE_MIN_DEEPSLEEP_TICK (10) /**< 进入深度睡眠最小 tick */
#endif

/* ========================================================================
 * Picothread 微线程
 * ======================================================================== */

#define EKCFG_PICOTHREAD (0) /**< 微线程 (依赖 LIST) */
#if EKCFG_PICOTHREAD == 1
#    define EKCFG_PICOTHREAD_SEM (0) /**< 微线程信号量 */
#    define EKCFG_PICOTHREAD_MSG (0) /**< 微线程消息队列 (依赖 RINGBUF) */
#    define EKCFG_PT_PRIO_LOWEST (31) /**< 微线程最低优先级，就绪队列档位数为该值 + 1 */
#endif

/* ========================================================================
 * 设备与总线框架 (dev)
 * ======================================================================== */

#define EKCFG_DEV (0) /**< 设备与总线框架 (依赖 LIST，开启 VFS 时自动挂载 /dev/<name>) */

/* ========================================================================
 * VFS 虚拟文件系统
 * ======================================================================== */

#define EKCFG_VFS (0) /**< VFS 虚拟文件系统 */
#if EKCFG_VFS == 1
#    define EKCFG_VFS_MAX_FDS        (16) /**< VFS 最多可以打开的文件数目 */
#    define EKCFG_VFS_MAX_NODES      (30) /**< VFS 最大节点数量 */
#    define EKCFG_VFS_NAME_LEN       (12) /**< VFS 节点的最大名称长度 (须为 4 的倍数) */
#    define EKCFG_VFS_TREE_DUMP_UTF8 (0) /**< VFS 树输出是否启用 UTF-8 线条支持 */
#endif

/* ========================================================================
 * Shell 模块
 * ======================================================================== */

#define EKCFG_SHELL (0) /**< Shell 子模块 (依赖 VFS) */
#if EKCFG_SHELL == 1
#    define EKCFG_SHELL_BUF_SIZE     (256) /**< Shell 的缓冲区大小（字节） */
#    define EKCFG_SHELL_PROMPT       "ek>" /**< Shell 提示符 */
#    define EKCFG_SHELL_CMD_MAX_ARGS (8) /**< Shell 命令中最大参数数量 */
#    define EKCFG_SHELL_UTF8         (0) /**< Shell 支持 UTF-8 处理 */
#    define EKCFG_SHELL_BUILTIN_CMDS (0) /**< 是否启用内置 Shell 命令总开关 (1=启用, 0=禁用) */
#    if EKCFG_SHELL_BUILTIN_CMDS == 1
#        define EKCFG_SHELL_BUILTIN_HELLO   (1) /**< 内置命令 hello */
#        define EKCFG_SHELL_BUILTIN_ECHO    (1) /**< 内置命令 echo */
#        define EKCFG_SHELL_BUILTIN_TREE    (1) /**< 内置命令 tree */
#        define EKCFG_SHELL_BUILTIN_CLEAR   (1) /**< 内置命令 clear */
#        define EKCFG_SHELL_BUILTIN_VERSION (1) /**< 内置命令 version */
#        define EKCFG_SHELL_BUILTIN_HELP    (1) /**< 内置命令 help */
#        if EKCFG_OS == 1
#            define EKCFG_SHELL_BUILTIN_PS (1) /**< 内置命令 ps（查看 RTOS 线程状态，依赖 EKCFG_OS=1） */
#        endif
#    endif
#    if EKCFG_OS == 1
#        define EKCFG_SHELL_CMD_THREAD (1) /**< 是否在独立线程中运行 Shell 命令（支持 Ctrl+C 打断） */
#        if EKCFG_SHELL_CMD_THREAD == 1
#            define EKCFG_SHELL_CMD_THREAD_DYNAMIC (0) /**< 命令线程栈分配方式 (0=静态复用缓冲 1=动态堆) */
#            define EKCFG_SHELL_CMD_THREAD_STACK   (2048) /**< 命令线程可用栈大小（字节） */
#        endif
#    endif
#endif

/* ========================================================================
 * OS / RTOS 内核模块
 * ======================================================================== */

#define EKCFG_OS (0) /**< 是否启用 RTOS (0=裸机 1=内置 RTOS) */
#if EKCFG_OS == 1
#    define EKCFG_OS_KERNEL_TIMEBASE_HZ         (1000000U) /**< OS 内核频率 */
#    define EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK (0U) /**< 0=关闭 1=边界指针检查 2=魔数染色 + 高水位线  */
#    define EKCFG_OS_KERNEL_STATS               (0) /**< 是否启用任务运行时间与 CPU 占用统计 (0=关闭 1=启用) */
#    define EKCFG_OS_KERNEL_TIMESLICE           (0) /**< 是否启用同优先级时间片轮转 (0=关闭 1=启用) */
#    if EKCFG_OS_KERNEL_TIMESLICE == 1
#        define EKCFG_OS_KERNEL_TIMESLICE_MS   (1U) /**< 时间片长度（毫秒） */
#        define EKCFG_OS_KERNEL_TIMESLICE_PRIO (0U) /**< 允许参与轮转的最高优先级阈值（0=全优先级参与） */
#    endif
#    define EKCFG_OS_THREAD_NAME_LEN   (16) /**< OS 线程名字的最大长度 */
#    define EKCFG_OS_THREADS_MAX       (16) /**< OS 最大线程数 (<= 64) */
#    define EKCFG_OS_THREAD_MIN_STACK  (256) /**< OS 线程最小栈大小（字节） */
#    define EKCFG_OS_THREAD_MIN_PRIO   (31U) /**< OS 线程最低优先级 (< 32) */
#    define EKCFG_OS_IDLE_THREAD_STACK (512) /**< OS 空闲线程栈大小（字节） */
#    define EKCFG_OS_ISR_WORKQ         (0) /**< 是否启用内核内置 ISR 工作队列 (0=关闭 1=启用) */
#    if EKCFG_OS_ISR_WORKQ == 1
#        define EKCFG_OS_ISR_WORKQ_PRIO  (0U) /**< 内核内置 ISR 工作队列线程优先级 */
#        define EKCFG_OS_ISR_WORKQ_STACK (1024U) /**< 内核内置 ISR 工作队列线程栈大小（字节） */
#    endif
#    define EKCFG_OS_TLS (0) /**< 是否启用线程局部存储 TLS（_Thread_local 与每线程独立 errno） */
#    if EKCFG_OS_TLS == 1
#        define EKCFG_OS_TLS_STATIC_SIZE (32U) /**< 静态线程缓冲区中为原生 TLS 数据块预留的字节数 */
#    endif
#endif

/* ========================================================================
 * Bootloader
 * ======================================================================== */
#define EKCFG_BOOT (0) /**< 是否启用 Bootloader (0=禁用 1=启用) */
#if EKCFG_BOOT == 1
#    define EKCFG_BOOT_ROLE          (0) /**< 当前镜像链接角色 (0=Bootloader 1=Application/Slot0) */
#    define EKCFG_BOOT_PROG_ALIGN    (4) /**< Flash 最小编程对齐字节数（2 的幂，1~32） */
#    define EKCFG_BOOT_XFER_BUF_SIZE (128) /**< Bootloader 校验/搬运临时缓冲区大小（字节，须为写对齐与 4 的倍数） */
#endif

/* ========================================================================
 * POSIX 兼容层 (posix)
 * ======================================================================== */
#define EKCFG_POSIX (0) /**< 是否启用 POSIX 兼容层 (0=禁用 1=启用，依赖 EKCFG_OS=1 与 picolibc) */
#if EKCFG_POSIX == 1
#    define EKCFG_POSIX_PTHREAD (1) /**< 是否启用 POSIX 线程与同步原语 (<pthread.h> / <sched.h>) */
#    if EKCFG_POSIX_PTHREAD == 1
#        define EKCFG_POSIX_PTHREAD_DEFAULT_STACK (2048U) /**< pthread_create() 默认栈大小（字节） */
#        define EKCFG_POSIX_PTHREAD_KEYS_MAX      (16U) /**< pthread_key_t 最大键数量 (<= 64) */
#    endif
#    define EKCFG_POSIX_SEM    (1) /**< 是否启用 POSIX 信号量 (<semaphore.h>) */
#    define EKCFG_POSIX_CLOCK  (1) /**< 是否启用 POSIX 时钟与休眠 (<time.h> / <unistd.h>) */
#    define EKCFG_POSIX_FS     (1) /**< 是否启用 POSIX 文件 I/O 与 poll（依赖 EKCFG_VFS=1） */
#    define EKCFG_POSIX_MQUEUE (1) /**< 是否启用 POSIX 命名消息队列 (<mqueue.h>) */
#    if EKCFG_POSIX_MQUEUE == 1
#        define EKCFG_POSIX_MQUEUE_MAX             (8U) /**< 最大并发命名消息队列数 */
#        define EKCFG_POSIX_MQUEUE_MAX_DESCS       (16U) /**< 最大同时打开的消息队列描述符数 */
#        define EKCFG_POSIX_MQUEUE_DEFAULT_MAXMSG  (8U) /**< 默认队列深度 */
#        define EKCFG_POSIX_MQUEUE_DEFAULT_MSGSIZE (64U) /**< 默认单条消息字节数 */
#    endif
#    define EKCFG_POSIX_TIMER (1) /**< 是否启用 POSIX 定时器 (timer_*) */
#    if EKCFG_POSIX_TIMER == 1
#        define EKCFG_POSIX_TIMERS_MAX        (16U) /**< 最大并发 POSIX 定时器数量 */
#        define EKCFG_POSIX_TIMER_WORKQ_STACK (1024U) /**< POSIX 定时器回调工作线程栈大小（字节） */
#    endif
#endif

#endif /* EK_CONF_H */
