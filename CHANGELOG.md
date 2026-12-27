# 更新日志

本文件记录 [ek_platform](https://github.com/EmbeddedKitOrg/EK_Platform) 的版本变更。

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循 [语义化版本](https://semver.org/lang/zh-CN/)。

## [Unreleased]

## [7.9.0] - 2026-12-27

### 新增

- **RTOS 线程运行时间统计与全线程状态快照接口（`EKCFG_OS_KERNEL_STATS`、`ek_os_thread_snapshot()`）**（`include/ek/os/thread.h`、`src/os/core/thread.c`、`src/os/kernel/{kernel,sched}.c`、`src/os/os_priv.h`、`port/arch/cortexm/context.S`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/os/Kconfig.os`、`tools/menuconfig.py`、`Doxyfile`、`README.md`、`README.en.md`）：
  - 新增可选配置项 `EKCFG_OS_KERNEL_STATS`（默认 `0`），接入 Kconfig、`menuconfig.py` 与 `Doxyfile`；开启后在 `os_thread_t::debug` 中累计每线程 CPU 运行时长 `run_time`，并在 Cortex-M PendSV 真实上下文切换点调用 `kernel_thread_time()` 结算切出线程耗时，同时于 `os_sched_start_first_locked()` 记录统计基准时刻 `g_stats_start_time`。
  - 新增结构化线程信息类型 `ek_os_thread_info_t` 与线程快照遍历接口 `ek_os_thread_snapshot()`：在单次内核临界区内原子采集所有有效线程的 `tid`、`name`、`state`、`prio`、`base_prio`、`stack_size`、栈高水位（`EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2` 时解锁后逐个刷新精确魔数峰值）及 `run_time`（自动补齐当前运行线程未切出段落）与同一时刻的统计总时长 `total_time`，支持 `out == NULL` 查询存活线程总数。
  - 精确化 `EK_OS_THREAD_TCB_SIZE` 静态计算宏（新增 `_EK_OS_TCB_DEBUG_SIZE`），覆盖 32/64 位平台下 `EKCFG_OS_KERNEL_STATS`、`EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK` 与 `EKCFG_OS_KERNEL_TIMESLICE` 的全部配置组合。
- **Shell 内置 `ps` 命令与按命令细粒度裁剪开关（`EKCFG_SHELL_BUILTIN_*`）**（`src/shell/shell.c`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/shell/Kconfig.shell`、`tools/menuconfig.py`、`Doxyfile`、`README.md`、`README.en.md`）：
  - 在 `EKCFG_OS == 1` 下新增内置 `ps` 命令（基于 `ek_os_thread_snapshot()`），按表格式输出全部存活线程的 `TID`、`NAME`、`STATE`、`PRIO`（含优先级继承标注 `curr(base)`）与 `STACK`（`EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2` 时展示 `used/size` 高水位）；开启 `EKCFG_OS_KERNEL_STATS == 1` 时额外展示 `CPU%` 与 `TIME(ms)`。
  - 保留 `EKCFG_SHELL_BUILTIN_CMDS` 作为总开关，在其下为 7 个内置命令分别新增条件编译开关 `EKCFG_SHELL_BUILTIN_{HELLO,ECHO,TREE,CLEAR,VERSION,HELP,PS}`（未定义时默认 `1` 保持向后兼容，其中 `EKCFG_SHELL_BUILTIN_PS` 依赖 `EKCFG_OS == 1`），并同步接入 `conf_internal.h` 约束校验、`ek_conf_template.h`、Kconfig、`menuconfig.py`、`Doxyfile` 与中英文 README。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 8 → 9、`EK_VERSION_PATCH` 0（`7.9.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.9.0`。
- **重构 `menuconfig.py` 为基于 Kconfig 树的自动数据驱动渲染**（`tools/menuconfig.py`、`src/core/Kconfig.core`）：
  - 移除 `render_ek_conf_h()` 中约 200 行硬编码宏清单，改为直接遍历 `kconf.node_iter()` 自动按顶层菜单分组、依赖有效性及符号类型（`bool`/`int`/`hex`/`string`）输出 `ek_conf.h`，按命名约定自动过滤含 `_KCONF_` 的内部辅助选项，后续新增 Kconfig 配置项不再需要修改生成脚本。
  - 将 `src/core/Kconfig.core` 中 4 个三态开关（`EKCFG_ASSERT`、`EKCFG_ASSERT_TINY`、`EKCFG_ASSERT_LOG`、`EKCFG_LOG_DEBUG`）改为 Kconfig 原生无 prompt 派生 `int` 符号（选 `AUTO` 时值为空自动省略 `#define`），与现有 `ek.config` / `boot.config` 完全兼容。
- **解除 Cortex-M RTOS 对 RAM 向量表重定向的强依赖，并支持无 VTOR 的 IPSR 软件中断分发**（`port/arch/cortexm/{context.S,arch_rtos.c,arch.c}`、`port/startup/cortexm/startup.S`、`include/ek/core/arch.h`、`include/ek/conf_internal.h`、`Kconfig`、`port/Kconfig.port`、`ek_conf_template.h`、`README.md`、`README.en.md`）：
  - 在 `context.S` 中将 `ek_svc_handler` / `ek_pendsv_handler` 设为 `ek_arch_start_first_thread` / `ek_arch_switch_thread` 的强 `.thumb_set` 别名（仅 `EKCFG_OS == 1` 编译），移除 `conf_internal.h` 与 `Kconfig` 中 `EKCFG_OS` 对 `EKCFG_ARCH_RAM_VECTOR == 1` 的强制依赖；`EKCFG_ARCH_RAM_VECTOR == 1` 时仍在 `arch_rtos.c` 保留 RAM 向量表安装。
  - 在 `EKCFG_ARCH_RAM_VECTOR == 0` 下默认启用基于 `IPSR` 的纯 Thumb-1 尾调用软件分发跳板 `ek_irq_dispatch` 与 `.bss` 外部中断分发表 `g_arch_irq_table`（无 `SCB->VTOR` 依赖，兼容 Cortex-M0/M0+/M3/M4/M7），同时解除 `EK_DEFINE_ARCH_IRQ()` 的 `RAM_VECTOR` 限制，使所有上层中断注册 API（`EK_DEFINE_ARCH_IRQ`、`ek_arch_irq_install`、`EK_DEFINE_OS_WORKQ_ISR`）在两种模式下完全一致。

### 修复

- **修复消息队列阻塞超时计算的有符号 64 位溢出隐患并优化快路径**（`src/os/ipc/msgq.c`）：将 `ek_os_msgq_send()` 与 `ek_os_msgq_recv()` 中的绝对到期时刻 `deadline` 由 `int64_t` 改为 `uint64_t` 无符号饱和加法与先比较再相减，消除传入极大 `timeout` 时的有符号溢出未定义行为；同时将 `deadline` 改为首次实际阻塞时懒计算，快路径不再额外读取硬件定时器。
- **修复延时工作项到期时刻计算与排序的有符号 64 位溢出隐患**（`include/ek/os/workq.h`、`src/os/ipc/workq.c`）：将 `ek_os_work_delay_t::deadline` 由 `int64_t` 统一为 `uint64_t`，改用无符号饱和加法与直接无符号大小比较，消除延时入队排序、到期搬运与睡眠余量计算中的有符号加减溢出 UB；同时在 `delay_list` 为空时跳过循环开头的硬件定时器读取。
- **修复互斥量与条件变量创建失败误返回 `NULL` 且句柄校验未拦截错误指针的回归问题**（`src/os/sync/mutex.c`、`src/os/sync/condvar.c`）：将 `ek_os_{mutex,condvar}_create*()` 失败返回值统一修正为 `ek_err_ptr(-EPERM / -EINVAL / -ENOMEM)`，并将 `_mutex_valid()` / `_condvar_valid()` 升级为 `ek_is_err_or_null()`。

## [7.8.0] - 2026-12-26

### 新增

- **RTOS 软件定时器模块（`ek/os/timer.h`）**（`include/ek/os/timer.h`、`src/os/core/timer.c`、`include/ek/mem/static_alloc.h`、`docs/groups.dox`、`CMakeLists.txt`、`README.md`、`README.en.md`）：
  - 基于内核无滴答超时队列新增轻量级软件定时器对象 `ek_os_timer_t`（不透明句柄），支持内核堆动态创建 `ek_os_timer_create()` 与调用者缓冲区静态创建 `ek_os_timer_create_static()`（配套 `EK_OS_TIMER_STATIC_ALIGN`、`EK_OS_TIMER_STATIC_BUF_SIZE`、`EK_OS_TIMER_STATIC_BUF()` 及自动注册宏 `EK_DEFINE_OS_TIMER()` / `EK_STATIC_ALLOC_ORDER_OS_TIMER`（`60`）），失败统一返回 `ek_err_ptr(-EXXX)`，静态对象销毁后通过生命周期魔数拒绝后续访问。
  - 提供线程、中断及定时器回调自身均可安全调用的运行期接口：`ek_os_timer_start()`（支持单次 `period == 0` 与周期 `period > 0` 模式，运行中重复调用自动原位重置倒计时）、`ek_os_timer_stop()`（幂等停止并清零周期步长）、`ek_os_timer_is_running()` 与 `ek_os_timer_remaining()`；周期到期时先续期下一周期再执行用户回调，支持回调内安全自停或改参重启。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 7 → 8、`EK_VERSION_PATCH` 1 → 0（`7.8.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.8.0`。
- **内核内部头文件与移植层注释标准化**（`src/os/os_priv.h`、`src/os/core/thread.c`、`src/os/sync/event.c`、`port/arch/cortexm/cm_priv.h`、`port/arch/cortexm/context.S`）：为 `os_priv.h` 全部内部控制块与分层原语补齐 Doxygen 契约注释（明确 `*_locked` 持锁前提），补全 `event.c` / `context.S` 文件头与 `cm_priv.h` 上下文帧字段注释并修正 PendSV 栈指针保存方向注释。

### 破坏性变更

- **RTOS 同步与 IPC 对象全面切换为不透明句柄**（`include/ek/os/{barrier,condvar,event,fifo,msgq,mutex,rwlock,sem,workq}.h`、`src/os/os_priv.h`、`src/os/{sync,ipc}/*.c`）：
  - 将上述 9 类 RTOS 控制块结构体定义由公开头文件迁入对应 `.c` 源文件与 `os_priv.h`，公开头仅保留前向声明 `typedef struct ek_os_xxx ek_os_xxx_t;`，隐藏内核私有布局并解除公开头对 `ek/container/list.h` 的传递依赖。
  - 新增各对象的静态对齐常量宏 `EK_OS_*_STATIC_ALIGN`，改用独立于完整结构体大小的 `EK_OS_*_STATIC_BUF_SIZE` 与 `EK_OS_*_STATIC_BUF()`（各 `.c` 内通过 `static_assert` 校验容量与对齐）；外部静态缓冲区若原通过 `alignof(ek_os_xxx_t)` 对齐，须迁移为 `EK_OS_*_STATIC_ALIGN` 或 `EK_OS_*_STATIC_BUF()`。
- **无滴答硬件定时器扩展助手重命名：`timer_ext.h` → `tickless.h`**（`include/ek/os/tickless.h`、`docs/groups.dox`、`README.md`、`README.en.md`）：
  - 将 `include/ek/os/timer_ext.h` 重命名为 `include/ek/os/tickless.h`，避免与软件定时器 `ek/os/timer.h` 命名混淆；类型、初始化宏及全部内联函数同步由 `ek_os_timer_ext_*` / `EK_OS_TIMER_EXT_INIT` 更名为 `ek_os_tickless_*` / `EK_OS_TICKLESS_INIT`，BSP 移植文件须同步更新头文件与符号名。

## [7.7.1] - 2026-12-25

### 变更

- 版本宏更新：`EK_VERSION_PATCH` 0 → 1（`7.7.1`）；同步更新 `Doxyfile` 默认版本号为 `v7.7.1`。
- **收口调度器逻辑当前线程查询并统一 `os_sched_current_thread()`**（`src/os/os_priv.h`、`src/os/kernel/{kernel,sched,waitq}.c`、`src/os/core/thread.c`、`src/os/sync/{barrier,condvar,event,mutex,rwlock}.c`、`src/os/ipc/{fifo,msgq,workq}.c`）：
  - 将原暴露于 `os_priv.h` 的 `os_sched_cur_thread_locked()`（优先返回待 PendSV 切入的 `g_next_thrd`）收回为 `sched.c` 内部 `static inline _sched_active_thread_locked()`，避免上层模块误用。
  - 在 `os_priv.h` 新增模块内公共接口 `os_sched_current_thread()`，始终返回实际运行于 CPU 的 `g_cur_thrd`，并将 `src/os/` 下 11 个调用点（除 `sched.c` 外）全部统一迁至该接口。
- 完善 `include/ek/os/event.h` 中 `ek_os_event_wait()` 与 `ek_os_event_wait_all()` 的 `reset` 参数注释，明确一次更新同时满足多个阻塞等待者时先全部唤醒再统一清位。

### 修复

- **修复 `ek_os_event` 句柄校验遗漏错误指针拦截**（`src/os/sync/event.c`）：将 `_event_valid()` 中的 `if (!e)` 改为 `if (ek_is_err_or_null(e))`，防止误传 `ek_err_ptr(...)` 导致非法解引用。

## [7.7.0] - 2026-12-25

### 新增

- **RTOS 事件标志组同步原语（`ek/os/event.h`）**（`include/ek/os/event.h`、`src/os/sync/event.c`、`include/ek/mem/static_alloc.h`、`CMakeLists.txt`、`README.md`、`README.en.md`）：
  - 新增 32 位事件标志组对象 `ek_os_event_t`，支持内核堆动态创建 `ek_os_event_create()` 与调用者缓冲区静态创建 `ek_os_event_create_static()`（配套 `EK_OS_EVENT_STATIC_BUF_SIZE`、`EK_OS_EVENT_STATIC_BUF()` 及自动注册宏 `EK_DEFINE_OS_EVENT()` / `EK_STATIC_ALLOC_ORDER_OS_EVENT`（`59`）），失败统一返回 `ek_err_ptr(-EXXX)`，静态对象销毁后通过生命周期魔数拒绝后续访问。
  - 提供按任意位等待 `ek_os_event_wait()`（OR）与按全部位等待 `ek_os_event_wait_all()`（AND），支持非阻塞（`timeout == 0` 返回 `-EAGAIN`）、Tickless 相对超时（`-ETIMEDOUT`）、线程打断（`-EINTR`）与对象销毁取消（`-ECANCELED`），可选返回本次命中的期望位图 `got`（`bits & events`）并在条件满足时原子清位（`reset`）。
  - 提供中断安全的写事件接口 `ek_os_event_post()`（增量按位或置位）、`ek_os_event_set()`（全量覆写）、`ek_os_event_set_masked()`（按掩码原子更新局部事件位）与 `ek_os_event_clear()`（清位）；触发时按快照广播唤醒全部满足条件的等待者，统一汇总清位并在 `os_timeout_defer` 区间内合并硬件闹钟重编。
- **等待队列定向唤醒原语 `os_waitq_wake_thread_locked()`**（`src/os/kernel/waitq.c`、`src/os/os_priv.h`、`src/os/core/thread.c`、`src/os/sync/mutex.c`、`src/os/sync/rwlock.c`）：
  - 新增定向摘除并唤醒指定等待线程的内核原语 `os_waitq_wake_thread_locked()`，供事件标志组按条件挑选唤醒使用，并同步收口 `thread.c`、`mutex.c`、`rwlock.c` 中重复的节点摘除与取消阻塞操作。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 6 → 7、`EK_VERSION_PATCH` 0（`7.7.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.7.0`。
- **平级拆分 `src/os/kernel/` 目录**（`src/os/kernel/{kernel,sched,timeout,waitq}.c`、`src/os/os_priv.h`、`CMakeLists.txt`、`README.md`、`README.en.md`）：
  - 将原 `src/os/core/` 中的内核底层机制（`kernel.c`、`sched.c`、`timeout.c`、`waitq.c`）平级拆出至 `src/os/kernel/`，`src/os/core/` 专注线程管理与 TID 表，形成 `kernel` / `core` / `sync` / `ipc` 四层目录结构，并同步更新构建脚本与中英文文档。

## [7.6.0] - 2026-12-22

### 新增

- **独立命名内存堆与静态声明宏（`ek/mem/heap.h`）**（`include/ek/mem/heap.h`、`src/mem/heap.c`、`include/ek/mem/static_alloc.h`）：
  - 新增独立 TLSF 内存堆句柄 `ek_heap_t`、按实例配置结构 `ek_heap_cfg_t`、统计快照 `ek_heap_stat_t`、静态对齐缓冲区宏 `EK_HEAP_STATIC_BUF()` 及静态注册顺序常量 `EK_STATIC_ALLOC_ORDER_HEAP`（`5`）。
  - 新增完整独立堆实例接口：`ek_heap_min_size()`、`ek_heap_default()`、`ek_heap_create_static()`、`ek_heap_create_static_ex()`、`ek_heap_destroy()` / `ek_heap_destroy_safely()`、`ek_heap_alloc()`、`ek_heap_calloc()`、`ek_heap_memalign()`、`ek_heap_realloc()`、`ek_heap_free()` / `ek_heap_free_safely()`、`ek_heap_pool_add()`、`ek_heap_pool_remove()`、`ek_heap_get_total_size()`、`ek_heap_get_used()`、`ek_heap_get_unused()` 与单次加锁统计 `ek_heap_get_stat()`；原有默认堆接口保持 100% 向后兼容。
  - 新增 `EK_DEFINE_HEAP()`、`EK_DEFINE_HEAP_IN()`、`EK_DEFINE_HEAP_EX()` 与 `EK_DEFINE_HEAP_IN_EX()` 链接器段静态注册宏，支持将多个独立内存堆分别放置到 `.bss`、`.tcmram`、`.sdram0_data` 等不同存储段，并按各实例容量自动推导或显式指定 `FL_INDEX_MAX` / `SL_INDEX_COUNT_LOG2`。
- **固定块大小分配器（`ek/mem/slab.h`）**（`include/ek/mem/slab.h`、`src/mem/slab.c`、`include/ek/mem/static_alloc.h`、`CMakeLists.txt`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/mem/Kconfig.mem`、`tools/menuconfig.py`、`Doxyfile`、`docs/groups.dox`）：
  - 新增可选配置项 `EKCFG_SLAB`（默认 `0`），接入 Kconfig、`menuconfig.py` 与 Doxygen `ek_mem_slab` 分组，并新增静态注册顺序常量 `EK_STATIC_ALLOC_ORDER_SLAB`（`6`）。
  - 采用侵入式单链表与懒初始化水位线（`bump`）实现严格 O(1) 初始化、分配与释放，每块零额外元数据开销且无外部碎片；内置关中断临界区保护（允许线程与中断上下文安全调用）、释放地址边界与步长对齐校验及生命周期魔数防误用。
  - 提供 `EK_SLAB_STRIDE()`、`EK_SLAB_STATIC_BUF()`、`ek_slab_create()`、`ek_slab_destroy()`、`ek_slab_alloc()`、`ek_slab_free()` / `ek_slab_free_safely()`、`ek_slab_total()` / `used()` / `unused()` / `peak()` 及静态自动注册宏 `EK_DEFINE_SLAB()` / `EK_DEFINE_SLAB_IN()`（懒初始化阶段不提前读写目标段内存）。
- **线性区域分配器（`ek/mem/arena.h`）**（`include/ek/mem/arena.h`、`src/mem/arena.c`、`CMakeLists.txt`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/mem/Kconfig.mem`、`tools/menuconfig.py`、`Doxyfile`、`docs/groups.dox`）：
  - 新增可选配置项 `EKCFG_ARENA`（默认 `0`），接入 Kconfig、`menuconfig.py` 与 Doxygen `ek_mem_arena` 分组。
  - 面向单线程/单次事务临时内存场景提供无锁 O(1) 线性推进分配器，支持指定对齐分配 `ek_arena_alloc_aligned()`、默认 `alignof(max_align_t)` 对齐分配 `ek_arena_alloc()`、清零数组分配 `ek_arena_calloc()`（内置对齐与乘法溢出防护）、整块回收 `ek_arena_reset()`、局部回滚存档点 `ek_arena_mark()` / `ek_arena_rewind()`、`ek_arena_total()` / `used()` / `unused()` / `peak()` 状态查询及 `EK_ARENA_STATIC_BUF()` 辅助宏。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 5 → 6、`EK_VERSION_PATCH` 0（`7.6.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.6.0`。
- **RTOS 内核三层目录分级与架构重构**（`src/os/os_priv.h`、`src/os/core/{timeout,sched,waitq,thread,kernel}.c`、`src/os/sync/{mutex,condvar,sem,rwlock,barrier}.c`、`src/os/ipc/{fifo,msgq,workq}.c`、`CMakeLists.txt`、`README.md`、`README.en.md`）：
  - 将 `src/os/` 划分为 `core/`（内核机制与线程核心）、`sync/`（同步原语）、`ipc/`（通信与异步执行）三层目录，保留单一分层契约头 `src/os/os_priv.h`（通过 `CMakeLists.txt` 的 `PRIVATE` 包含路径提供，不向外部暴露），对外公开头文件 `include/ek/os/*.h` 与汇编上下文切换接口（`context.S`）保持 100% 兼容。
  - 将原 `kernel.c` 拆分为 4 个单向依赖模块：`timeout.c`（Tickless 64 位单调时钟、通用侵入式 `os_timeout_t` 超时链表与嵌套延迟批量硬件闹钟同步）、`sched.c`（就绪队列与位图、线程状态机、调度判决与单一收口时间片策略）、`waitq.c`（优先级有序等待队列原语）与瘦身后的 `kernel.c`（启动装配、Idle 线程、栈溢出检测与顶层查询）。
  - 职责归位并彻底消除反向依赖：将带 generation 位的 TID 槽位表迁回 `core/thread.c`；将链式优先级继承传播、线程退出/取消等锁清理及条件变量 Wait Morphing 迁回 `sync/mutex.c`，并借助 `os_timeout_t` 回调机制使 `timeout.c` 与 `sched.c` 对互斥量完全零感知。
  - 在私有 `os_thread_t` 中通过互斥 `union` 复用 `state_node` / `timeout` 并紧凑排布状态位域，在不修改公开 `EK_OS_THREAD_TCB_SIZE` 的前提下严格满足 32/64 位全部 Kconfig 组合的编译期静态断言。
- **第三方 TLSF 源码解耦与按实例运行时参数化**（`third_party/tlsf/tlsf.h`、`third_party/tlsf/tlsf.c`、`src/mem/heap.c`、`README.md`、`README.en.md`）：
  - 剥离 `third_party/tlsf` 对 `ek/conf_internal.h` 及 `EKCFG_*` 宏的耦合，精简无用编译器分支与 `_DEBUG` 测试代码；诊断输出接入 `ek_log`（不再直接调用 `printf`），独立编译时自动退化为空实现。
  - 将 TLSF 的 `FL_INDEX_MAX`（`10..30`）与 `SL_INDEX_COUNT_LOG2`（`1..5`）由全局编译期常量升级为 `control_t` 实例字段并动态排布紧凑 `blocks[]` 矩阵；相应更新 `tlsf_create()`、`tlsf_create_with_pool()`、`tlsf_size()`、`tlsf_block_size_max()` 签名，新增 `tlsf_size_of()` 与 `tlsf_block_size_max_of()`。
  - 堆管理层改由内部函数 `_heap_resolve_params()` 在运行时按实例容量自动推导最优 `FL` / `SL`，同步更新中英文 `README.md` / `README.en.md` 内存子系统说明。

### 修复

- **修复上游 TLSF `tlsf_add_pool()` 边界检查隐患**（`third_party/tlsf/tlsf.c`）：修正 `pool_bytes == block_size_max` 时可能引发 `sl_bitmap[FL_INDEX_COUNT]` 越界写的问题（收紧为 `pool_bytes >= max_size`），并补充 `bytes <= pool_overhead` 下溢保护。

### 破坏性变更

- **对象创建类返回指针接口统一迁移至 Linux 风格错误指针（`ek_err_ptr()`）**（`include/ek/{mem,os,container,sched}/*.h`、`src/{mem,os,container,sched,dev}/*.c`、`README.md`、`README.en.md`）：
  - 分场景落地错误指针约定：多原因失败的对象工厂创建接口（`ek_heap_create_static*`、`ek_os_{mutex,sem,rwlock,condvar,barrier,fifo,msgq,workq}_create*`、`ek_ringbuf_create*`、`ek_snapshot_create*`、`ek_stack_create*`、`ek_streambuf_create*`、`ek_str_create` / `ek_str_slice`、`ek_pt{,_sem,_msg}_create`、`ek_evoke_{task,event}_create`）失败时统一返回 `ek_err_ptr(-EXXX)`（按实际原因返回 `-EPERM` / `-EINVAL` / `-ENOMEM` 或透传子调用错误码），不再返回 `NULL`；调用方须将失败判定由 `if (!p)` 迁移为 `if (ek_is_err(p))` 并通过 `ek_ptr_err(p)` 提取错误码。
  - 内存分配类（`ek_malloc` / `ek_heap_alloc*` / `ek_slab_alloc` / `ek_arena_alloc*` / `ek_shared_ptr_*`）与查找/查询类（`ek_*_find` / `ek_heap_default` / `ek_os_workq_isr` / `ek_pt_suspend` / `ek_pt_active`）保持返回 `NULL`。
  - 全库下游句柄合法性校验统一升级为 `ek_is_err_or_null()`，防止误传错误指针引发非法解引用；同步升级各 `EK_DEFINE_*` 静态注册宏及内部驱动/调度器调用点（`i2c_bus`、`spi_bus`、`serial`、`workq`、`picothread`、`evoke`），将底层真实负错误码原样向上透传。
- **移除全局编译期 TLSF 参数配置宏与 Kconfig 选项**（`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/mem/Kconfig.mem`、`tools/menuconfig.py`）：移除 `EKCFG_HEAP_MAX_POOL_SIZE`、`EKCFG_TLSF_FL_INDEX_MAX`、`EKCFG_TLSF_SL_INDEX_COUNT_LOG2`、`EKCFG_KCONF_TLSF_ADVANCED` 及内部推导宏 `_EK_TLSF_FL_MAX_AUTO` / `_EK_TLSF_SL_LOG2_AUTO`，相关参数改为运行时自动推导或按实例配置（`ek_heap_cfg_t` / `EK_DEFINE_HEAP*_EX`）；直接调用底层 `tlsf_create*()` / `tlsf_size()` / `tlsf_block_size_max()` 的外部代码须同步补充 `fl_index_max` / `sl_index_count_log2` 参数。

## [7.5.0] - 2026-12-21

### 新增

- **跨架构纯头文件原子操作模块（`ek/core/atomic.h`）**（`include/ek/core/atomic.h`、`docs/groups.dox`）：
  - 提供强类型原子结构体（`ek_atomic_i32_t`、`ek_atomic_u32_t`、`ek_atomic_size_t`、`ek_atomic_ptr_t`、`ek_atomic_bool_t`）及静态初始化宏 `EK_ATOMIC_INIT()`，在编译期阻止非原子直接读写；32 位 MCU 上不提供 64 位原子类型，避免隐式引入 `libatomic` 链接依赖。
  - 定义五种内存序（`EK_ATOMIC_RELAXED` / `ACQUIRE` / `RELEASE` / `ACQ_REL` / `SEQ_CST`）与三级屏障原语（`ek_atomic_compiler_barrier()`、`ek_atomic_signal_fence()`、`ek_atomic_thread_fence()`）。
  - 支持无锁硬件指令与临界区自适应实现：Cortex-M3/M4/M7/M23/M33/M55、RISC-V A 扩展与 Host 平台直接映射编译器 `__atomic_*` 内建指令，无硬件 RMW 指令的单核 MCU（如 Cortex-M0、无 A 扩展 RISC-V、ARMCC 5）自动回退至 `ek_arch_irq_lock()` / `ek_arch_irq_unlock()`。
  - 同时提供显式类型接口（`ek_atomic_<tag>_*`）与统一泛型封装（C11 `_Generic` / C++ 函数重载），覆盖 `init`、`load`、`store`、`xchg`、`cas`、`cas_weak` 以及整型 `fetch_add` / `fetch_sub` / `fetch_and` / `fetch_or` / `fetch_xor`（均含 `*_explicit` 内存序版本），同步接入 Doxygen `ek_core_atomic` 分组。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 4 → 5、`EK_VERSION_PATCH` 1 → 0（`7.5.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.5.0`。
- **容器模块统一迁移至内置 `ek/core/atomic.h`**（`include/ek/container/streambuf.h`、`src/container/streambuf.c`、`src/container/shared_ptr.c`）：
  - `ek_shared_ptr` 移除标准 `<stdatomic.h>` 依赖，引用计数改为 `ek_atomic_u32_t` 及 `ek_atomic_*_explicit` 原语。
  - `ek_streambuf` 读写游标 `in` / `out` 升级为 `ek_atomic_size_t`，改用 `ek_atomic_init` / `load_explicit` / `store_explicit` 替代裸 `__atomic_*` 内建调用与非原子直接访问，统一跨编译器及无硬件原子平台的兼容性。

## [7.4.1] - 2026-12-19

### 新增

- **Shell 同步命令标志与导出宏**（`include/ek/shell/shell.h`、`src/shell/shell.c`）：
  - 在 `ek_shell_cmd_t` 中新增 `uint32_t flags` 字段，定义 `EK_SHELL_CMD_FLAG_NONE` 与 `EK_SHELL_CMD_FLAG_SYNC` 标志位。
  - 新增 `EK_DEFINE_SHELL_CMD_EX(name, fn, flags)` 与 `EK_DEFINE_SHELL_CMD_SYNC(name, fn)` 静态导出宏（原有 `EK_DEFINE_SHELL_CMD` 与 `ek_shell_cmd_register` 保持 100% 向后兼容）；标记为 `SYNC` 的命令即使在 `EKCFG_SHELL_CMD_THREAD=1` 下也始终在 Shell 主线程原地同步执行，适用于需要独占控制台输入流的协议命令（如 YMODEM OTA）。

### 优化

- **Shell 命令线程化支持阻塞输入流零轮询唤醒**（`include/ek/shell/shell.h`、`src/shell/shell.c`）：
  - 前台命令线程在返回退出前主动置位 `exiting` 并调用 `ek_os_thread_interrupt(shell_tid)`，直接打断阻塞在输入流（如串口 `rx_sem`）上的 `ek_vfs_read()` 并返回 `-EINTR`，由 `_shell_cmd_reap()` 立即完成线程回收与提示符重显；应用侧可直接使用阻塞模式串口 fd 驱动 `ek_shell_step()`，摆脱定时轮询开销，同时兼容非阻塞 `in_fd` 与 `ek_shell_input()`。
  - 合并 `_shell_exec()` 中线程化与同步模式重复的参数解析、查表、报错及退出码打印代码，抽出 `_shell_cmd_spawn()`，并规范命令线程优先级计算的 `EK_MIN` 整数类型转换。

## [7.4.0] - 2026-12-19

### 新增

- **错误指针工具与紧凑错误名查询模块（`ek/core/err.h`）**（`include/ek/core/err.h`、`src/core/err.c`、`CMakeLists.txt`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/core/Kconfig.core`、`tools/menuconfig.py`、`Doxyfile`、`docs/groups.dox`）：
  - 复用标准 `<errno.h>`，新增 Linux 风格的错误指针编码/解码内联函数：`EK_MAX_ERRNO`（`4095`）、`ek_err_ptr()`、`ek_ptr_err()`、`ek_is_err()` 与 `ek_is_err_or_null()`。
  - 新增仿 Linux `lib/errname.c` 的紧凑错误名查询接口 `ek_errname(int err)`，以静态查找表与正负偏移复用字面量覆盖 39 个常用 POSIX 错误码（`0` 返回 `"OK"`，负码返回 `"-EBUSY"`，正码返回 `"EBUSY"`，未知码返回 `"-EUNKNOWN"` / `"EUNKNOWN"`）。
  - 新增配置项 `EKCFG_ERR_NAME`（默认 `!EKCFG_MINIMAL`，极简模式自动关闭，关闭时 `ek_errname()` 内联返回 `""`，零 Flash 占用），同步接入 Kconfig、`menuconfig.py` 与 Doxygen `ek_core_err` 分组。
- **Shell 命令独立线程化与两段式 `Ctrl+C` 打断**（`include/ek/shell/shell.h`、`src/shell/shell.c`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/shell/Kconfig.shell`、`tools/menuconfig.py`、`Doxyfile`）：
  - 在 `EKCFG_OS=1` 环境下新增 `EKCFG_SHELL_CMD_THREAD`（默认 `1`）、`EKCFG_SHELL_CMD_THREAD_DYNAMIC`（默认 `0`，静态复用命令线程栈）与 `EKCFG_SHELL_CMD_THREAD_STACK`（默认 `2048`，须 `>= EKCFG_OS_THREAD_MIN_STACK`）配置项。
  - 新增 `ek_shell_is_cancelled(const void *sh)` 查询接口，支持前台命令两段式 `Ctrl+C` 终止（首次触发软打断 `ek_os_thread_interrupt()` 并置取消标志供命令协作退出，再次触发硬强杀 `ek_os_thread_abort()`；空闲态按 `Ctrl+C` 清空当前编辑行）。
- **RTOS 线程中断与强制终止接口**（`include/ek/os/thread.h`、`src/os/thread.c`、`src/os/kernel.c`）：
  - 新增 `ek_os_thread_interrupt(int tid)`：支持在线程与 ISR 上下文唤醒处于 `BLOCK` 态的目标线程并返回 `-EINTR`，若阻塞在互斥量上则同步重算持有者的继承优先级。
  - 新增 `ek_os_thread_abort(int tid)`：强制终止指定线程（标记 `DEAD` 并设置退出码 `(void *)(intptr_t)-ECANCELED`，自动释放其持有的互斥量并唤醒等待者与 joiner；禁止在 ISR 调用或终止 idle 线程，对持有 `sched_lock` 的他线程返回 `-EBUSY`）。
  - 完善 `ek_os_thread_sleep()` 支持被 `ek_os_thread_interrupt()` 提前打断并返回 `-EINTR`；完善 `kernel_thread_dead_locked()` 在终止阻塞线程时同步硬件定时器并重算互斥量继承优先级；将 `EK_OS_THREAD_TCB_SIZE` 移出 `EKCFG_STATIC_ALLOC` 条件块以便手动静态创建线程使用。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 3 → 4、`EK_VERSION_PATCH` 0（`7.4.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.4.0`。
- **剥离库内 libc `strerror()` 依赖**（`src/mem/static_alloc.c`、`src/boot/boot.c`）：将库内全部 `strerror(-err)` 日志输出替换为 `ek_errname(err)` 与数字错误码并排打印（`%s (%d)`），彻底消除 `picolibc` 的 `_strerror_r` 与全量英文错误字符串表链接开销（实测 Bootloader 镜像缩减约 2.67 KB Flash）。
- 调整 `include/ek/conf_internal.h` 中 OS 配置区块顺序并同步更新中英文 `README.md` / `README.en.md`。

### 破坏性变更

- **RTOS 顶层开关宏更名**：全仓库配置宏 `EKCFG_RTOS` 统一更名为 `EKCFG_OS`（涉及 `ek_conf.h`、`Kconfig`、`menuconfig.py` 及所有条件编译判断），升级时须将项目配置中的 `EKCFG_RTOS` 同步替换为 `EKCFG_OS`。

## [7.3.0] - 2026-12-17

### 新增

- **无滴答 RTOS 同优先级时间片轮转（Round-Robin）**（`src/os/kernel.c`、`src/os/os_priv.h`、`src/os/thread.c`、`include/ek/os/thread.h`、`include/ek/conf_internal.h`、`ek_conf_template.h`、`src/os/Kconfig.os`、`tools/menuconfig.py`）：
  - 新增配置项 `EKCFG_OS_KERNEL_TIMESLICE`（默认 `0`）、`EKCFG_OS_KERNEL_TIMESLICE_MS`（默认 `1U`，`>= 1`）与 `EKCFG_OS_KERNEL_TIMESLICE_PRIO`（默认 `0U`，数值 `>=` 该阈值的线程参与轮转，用于保护高优先级硬实时任务不被时间片打断），并同步接入 Kconfig 树与 `menuconfig.py` 校验及代码生成。
  - 在 TCB 中新增剩余时间片字段 `sched.time_slice`（同步调整 `EK_OS_THREAD_TCB_SIZE` 预留大小），内核采用全局单例 `s_slice_ddl` 跟踪当前线程时间片截止时刻，仅在同优先级就绪队列非空且优先级达标时武装定时器（无竞争者时零额外中断开销）。
  - 支持高优先级抢占时扣减并保留剩余时间片、`sched_lock` 持锁期间到期延后至 `ek_os_kernel_sched_unlock()` 归零后立即让出，以及线程退出/挂起/改优先级时的自动装载与撤防。
- **RTOS 硬件定时器位宽扩展内联助手（`ek/os/timer_ext.h`）**（`include/ek/os/timer_ext.h`、`docs/groups.dox`）：
  - 新增纯头文件状态结构 `ek_os_timer_ext_t`（`EK_OS_TIMER_EXT_INIT(bit_width)`）与 7 个零开销 `static inline` 辅助函数（`ek_os_timer_ext_mask()`、`ek_os_timer_ext_reset()`、`ek_os_timer_ext_overflow()`、`ek_os_timer_ext_sync_overflow()`、`ek_os_timer_ext_now()`、`ek_os_timer_ext_calc_target()`、`ek_os_timer_ext_is_expired()`），统一封装 16/24/32 位递增硬件计数器的 64 位高位扩展、溢出竞态同步、半量程截断与回绕越界判定，大幅降低 BSP 定时器移植复杂度。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 2 → 3、`EK_VERSION_PATCH` 2 → 0（`7.3.0`）；同步更新 `Doxyfile` 默认版本号为 `v7.3.0`。
- **收敛 RTOS 内核硬件定时闹钟入口**（`src/os/kernel.c`）：将 `kernel_thread_block_locked()` 与 `ek_os_kernel_announce_isr()` 中对 `s_timer_ops.set_timeout()` 的直接调用统一收敛至 `_timer_sync()`，复用同一硬件单次闹钟比较并下发阻塞超时与时间片的最早截止时刻。
- 同步更新 `README.md` 与 `README.en.md` 补充时间片轮转特性、配置项及 `ek/os/timer_ext.h` 移植辅助说明。

## [7.2.2] - 2026-12-14

### 变更

- 版本宏更新：`EK_VERSION_PATCH` 1 → 2（`7.2.2`）。
- 同步更新 `Doxyfile` 默认版本号为 `v7.2.2`。

### 移除

- 移除 `include/ek/core/arch.h` 中冗余的 `HardFault_IRQn` 宏兜底定义（Cortex-M 故障异常已在 `startup.S` 中统一提供 `.weak ek_*_handler` 覆写入口，无需通过 `EK_DEFINE_ARCH_IRQ(HardFault_IRQn, ...)` 安装）。

## [7.2.1] - 2026-12-14

### 新增

- **Doxygen 分模块 API 文档与 GitHub Pages 自动部署**（`Doxyfile`、`docs/`、`.github/workflows/deploy-docs.yml`）：
  - 新增零侵入式模块分组配置（`docs/groups.dox`、`docs/doxy_filter.py`、`docs/DoxygenLayout.xml`），自动将 9 大子系统、41 个公共头文件按模块树分层呈现，并集成 `doxygen-awesome-css` v2.5.0 明暗双色主题与自定义样式覆写。
  - 新增 GitHub Actions 文档构建与部署工作流（自动匹配 `def.h` 版本号并发布至 `https://embeddedkitorg.github.io/EK_Platform/`）。

### 变更

- 版本宏更新：`EK_VERSION_PATCH` 0 → 1（`7.2.1`）。
- **Cortex-M 故障 Coredump 解耦为独立通用入口 `ek_arch_coredump`**（`port/arch/cortexm/fault.S`、`port/arch/cortexm/arch_coredump.c`、`port/startup/cortexm/startup.S`、`include/ek/core/arch.h`）：
  - `fault.S` 不再直接强定义覆盖 `ek_hardfault_handler`，而是导出强符号 `ek_arch_coredump` 并转交 `ek_arch_coredump_c()`（通过 `__get_IPSR()` 自动识别并输出 `HARDFAULT` / `MEMMANAGE` / `BUSFAULT` / `USAGEFAULT` 标题）。
  - `startup.S` 中 `ek_hardfault_handler`、`ek_memmanage_handler`、`ek_busfault_handler`、`ek_usagefault_handler` 全部定义为 `.weak` 函数体并默认 `b ek_arch_coredump`（同时提供兜底弱符号 `ek_arch_coredump`），应用层可按需单独覆写任一故障异常。
- 在 `README.md` 与 `README.en.md` 中新增在线 API 文档链接、本地生成说明，并同步通用故障 Coredump（`ek_arch_coredump`）及 `port/arch/stub/arch_stub.c` 集成说明。

## [7.2.0] - 2026-12-13

### 新增

- **设备与总线框架（`EKCFG_DEV=1`）**（`include/ek/dev/{dev,i2c_bus,spi_bus,serial}.h`、`src/dev/`）：
  - 新增统一设备抽象 `ek_dev_t`、`ek_dev_ops_t` 与 `ek_dev_register()` / `ek_dev_unregister()` / `EK_DEFINE_DEV`（启用 `EKCFG_VFS=1` 时自动挂载至 `/dev/<name>`）。
  - 新增 `i2c_bus` 与 `spi_bus` 总线及设备模型（启用 `EKCFG_OS=1` 时自动持有互斥锁保护并发访问）。
  - 新增串口设备抽象 `ek_serial_t`（底层基于 `ek_streambuf`，提供 TX DMA 零拷贝辅助接口 `ek_serial_tx_dma_get_isr()` / `ek_serial_tx_dma_done_isr()`，并在中断/异常上下文中自动走 `ops->putc` 轮询发送以保障日志与 Coredump 输出）。
- **无锁 SPSC 字节流环形缓冲区（`EKCFG_STREAMBUF=1`）**（`include/ek/container/streambuf.h`、`src/container/streambuf.c`）：
  - 仿 Linux `kfifo` 的 2 的幂容量无锁字节流容器，提供动态/静态创建、`EK_DEFINE_STREAMBUF`、批量读写/窥视及 DMA 线性区间零拷贝接口。
- **RTOS 读写锁与内核查询接口**（`include/ek/os/rwlock.h`、`src/os/rwlock.c`、`include/ek/os/kernel.h`、`include/ek/os/workq.h`）：
  - 新增写者优先读写锁 `ek_os_rwlock_t`（动态/静态创建、`EK_DEFINE_OS_RWLOCK`、`rdlock` / `wrlock` / `tryrdlock` / `trywrlock` / `unlock`）。
  - 新增 `ek_os_kernel_is_running()`、`ek_os_kernel_thread_name(int tid)`、`ek_os_work_to_delay()` 及静态对齐缓冲区声明宏 `EK_*_STATIC_BUF`。
- **Cortex-M HardFault Coredump 与架构抽象层重构**（`port/arch/cortexm/{cm_priv.h,arch.c,arch_boot.c,arch_coredump.c,arch_rtos.c,fault.S}`、`port/arch/stub/arch_stub.c`）：
  - 新增独立汇编 `ek_hardfault_handler`（`fault.S`）与 `ek_arch_hardfault_c()`（`arch_coredump.c`），带防重入保护，打印 RTOS 当前线程名与 `tid`、`R0-R12`/`LR`/`PC`/`xPSR`/`SP`/`MSP`/`PSP` 及 SCB 故障寄存器（`CFSR`/`HFSR`/`DFSR`/`AFSR`/`MMFAR`/`BFAR`），并提供弱钩子 `ek_arch_coredump_hook()`。
  - 抽离跨架构可选能力弱桩至 `port/arch/stub/arch_stub.c`，按职责拆分 Cortex-M 架构文件，并在 `arch.h` 中补齐缺失的 `HardFault_IRQn` 定义。
- **模块化 Kconfig 与 Textual `menuconfig` 配置生成器**（`Kconfig`、`port/Kconfig.port`、`src/*/Kconfig.*`、`tools/menuconfig.py`）：
  - 按模块拆分 `Kconfig.<module>` 配置树并由顶层 `Kconfig` 通过 `rsource` 统一引入，完整映射全部 `EKCFG_*` 选项（通过 `choice`/`select` 前置处理调度器互斥、容器依赖与 2 的幂对齐，并为跟随 `Debug`/`Release` 的断言/日志项提供 `Auto / Enable / Disable` 三态选择；全部文件通过 `kconfcheck` 检查）。
  - 新增 `tools/menuconfig.py`（基于 `esp-idf-kconfig` 的 `esp_menuconfig` Textual TUI），支持 `--config` / `--out` / `--gen-only` / `--check`，可在同一工程内为 App 与 Bootloader 分别维护独立 `.config`，并在退出后执行跨字段约束校验、按既定 `EKCFG_*` 格式输出带 `// clang-format off/on` 包裹的 `ek_conf.h`（仅在内容变化时写盘，零侵入现有构建系统）。
- **双槽 Bootloader 与 `SLOT1` 流式写入模块**（`EKCFG_BOOT=1`、`include/ek/boot/boot.h`、`src/boot/boot.c`）：
  - 定义固定 32 字节小端镜像元数据 `ek_boot_meta_t`（位于槽位末尾 `slot_end - 32`，含魔数 `0x424F4F54`、版本号、正文大小、正文 CRC-32 与元数据前 28 字节 `meta_crc` 双层 IEEE 802.3 校验）。
  - 采用调用方持有上下文与缓冲区的无状态设计（`boot.c` 零 `.data`/`.bss` 静态占用）：单介质操作表 `ek_boot_flash_ops_t` 通过 `ek_boot_ops_t` 按 `.slot0`/`.slot1` 组合（`.slot1 == NULL` 时复用 `.slot0`，支持可选硬件 `.crc` 加速回调）。
  - 提供面向 `EKCFG_BOOT_ROLE=0` 的启动仲裁接口 `ek_boot_run()` 与弱入口 `ek_boot_main()`（双槽版本号仲裁、自动回退、升级搬运与跳转前打印 `addr`/`ver`/`size`/`crc`），以及全角色可用的 `SLOT1` 流式写入接口 `ek_boot_writer_init()` / `ek_boot_writer_write()` / `ek_boot_writer_finish()`。
  - 新增配置项 `EKCFG_BOOT_ROLE`（默认 `0`）、`EKCFG_BOOT_PROG_ALIGN`（默认 `4`，`1..32` 的 2 的幂）与 `EKCFG_BOOT_XFER_BUF_SIZE`（默认 `128`，须满足 `>= EKCFG_BOOT_PROG_ALIGN` 且同时为 `EKCFG_BOOT_PROG_ALIGN` 与 `4` 的倍数）。
- **单工程双目标 Bootloader 构建与固件打包工具**（`CMakeLists.txt`、`cmake/boot.cmake`、`tools/mkimage.py`）：
  - 新增 `ek_platform_add_bootloader()` CMake 函数，在同一工程内独立构建链接到 `BOOT` 分区的 Bootloader 目标（自动固定 `EK_PLATFORM_BOOT_ROLE=0`，支持独立 `CONF`/`BOARD`/`SOC` 与 `--whole-archive` SoC 静态库链接）。
  - 新增 `ek_platform_pack_image()` 与纯 Python 3 标准库工具 `tools/mkimage.py`，自动解析链接脚本 `SLOT0` 范围并在 `POST_BUILD` 生成带末尾 32B `ek_boot_meta_t` 的 32-bit Intel HEX（`*_signed.hex`）与紧凑 OTA 二进制包（`*_ota.bin`，支持 `meta-first`/`meta-last`）。
- **统一板级校验头文件与 Bootloader 分区布局**（`include/ek/board_internal.h`、`ek_board_template.h`）：
  - 新增 `EKLD_BOOT_*`、`EKLD_SLOT0_*`、`EKLD_SLOT1_*`、`EKLD_BOOT_HDR_SIZE` 与片外备选槽位开关 `EKLD_SLOT1_EXTERNAL`（设为 `1` 时跳过与片内 `BOOT`/`SLOT0` 的重叠校验且不在链接脚本 `MEMORY` 中声明 `SLOT1`）。
- **极简配置预设、向量表开关与架构重启/跳转原语**：
  - 新增 `EKCFG_MINIMAL` 配置预设与 `ek_conf_minimal_template.h` 极简白名单模板。
  - 新增 `EKCFG_ARCH_RAM_VECTOR` 开关控制 Cortex-M SRAM 向量表重定位（`EKCFG_OS=1` 时强制要求为 `1`）。
  - 新增 `ek_arch_boot_jump()` 固件跳转原语与 `ek_arch_reboot()` 系统重启接口（覆盖 Cortex-M、RISC-V 与 Host 平台）。
- **RTOS 时间单位转换与日志时间戳集成**：
  - `include/ek/os/kernel.h` 新增 `EK_OS_TO_MSEC()` 与 `EK_OS_TO_SEC()` 转换宏；开启 `EKCFG_OS=1` 时 `ek_port_log_get_tick()` 默认接入 `EK_OS_TO_MSEC(ek_os_kernel_time())`。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 1 → 2（`7.2.0`）。
- **所有 `EK_DEFINE_*` 句柄移除默认 `static` 修饰符**：外部句柄变量默认具备外部链接以支持跨文件 `extern` 引用，内部存储缓冲与静态初始化回调仍保持 `static`。
- **链接脚本生成统一由 `board_internal.h` 校验**（`cmake/linker/cortexm.ld.S`、`cmake/linker/riscv.ld.S`、`cmake/linker.cmake`）：链接脚本预处理直接 `#include "ek/board_internal.h"` 完成分区、对齐与角色区域映射。
- **日志与断言关闭态行为优化**：
  - `EKCFG_LOG_BUF_SIZE` 默认值由 `256` 调整为 `128` 字节；关闭 `EKCFG_LOG=0` 时 `EK_LOG_*` 宏编译为空实现。
  - 关闭 `EKCFG_ASSERT=0` 时 `ek_assert` 直接回退至标准库 `assert`。
- **自动初始化导出重构为 5 阶段（`BOOT / CORE / BOARD / SERVICE / APP`）**（`include/ek/core/export.h`、`src/mem/heap.c`、`src/vfs/vfs_core.c`、`src/sched/evoke.c`、`src/sched/picothread.c`、`src/mem/static_alloc.c`、`src/core/io.c`）：
  - 新增 `CORE` 阶段（位于 `BOOT` 之后、`BOARD` 之前），将不依赖外设硬件的纯软件底座（`ek_heap_init`、`ek_vfs_init`、`ek_evoke_init`、`ek_pt_init`）与 `ek_static_alloc_init` 整体迁入 `CORE`，使板级驱动在 `BOARD` 阶段可直接单阶段初始化并安全开启中断/DMA。
  - 将 `ek_io_init` 保留在 `BOARD` 之后的 `SERVICE` 阶段，并在 `static_alloc.c` 中新增 `SERVICE` 阶段延迟失败告警（`EK_EXPORT_ORDER_SERVICE_STATIC_ALLOC_REPORT`），避免 `CORE` 阶段静态对象初始化失败日志因 IO 未就绪被静默吞掉。
- **CMake 构建与打包流程优化**：优化工具链配置、链接依赖、picolibc 缓存与固件打包规则。

### 修复

- 修复 `cmake/gcc-embedded-common.cmake` 中 `CMAKE_C_FLAGS_*` / `CMAKE_CXX_FLAGS_*` 使用 `*_INIT` 导致 `GNU.cmake` 在 `Release` 模式下追加 `-O3` 覆盖 `-Os` 的问题，改为直接预置 `CACHE` 变量。

### 破坏性变更

- **导出宏与阶段常量更名**：移除 `EK_EXPORT_COMPONENT` 及 `EK_EXPORT_ORDER_COMPONENT_*`，拆分替换为 `EK_EXPORT_CORE`（`EK_EXPORT_ORDER_CORE_*`）与 `EK_EXPORT_SERVICE`（`EK_EXPORT_ORDER_SERVICE_*`）；`ek_export_phase_e` 枚举由四阶段调整为 `BOOT / CORE / BOARD / SERVICE / APP` 五阶段。
- **移除 VFS 总线模型**：删除 `include/ek/vfs/vfs_bus.h`、`src/vfs/vfs_bus.c` 及 `EK_DEFINE_VFS_BUS` / `EK_DEFINE_VFS_BUS_DEV`，总线与设备驱动统一迁移至独立子系统 `ek/dev`（`EKCFG_DEV=1`）。
- **OS 侵入式队列更名**：`include/ek/os/kfifo.h` / `src/os/kfifo.c` 及全部 `ek_os_kfifo_*` / `EK_DEFINE_OS_KFIFO` 符号更名为 `fifo.h` / `fifo.c` / `ek_os_fifo_*` / `EK_DEFINE_OS_FIFO`。
- **Cortex-M `startup.S` 核心异常向量统一命名**：`Reset_Handler`、`NMI_Handler`、`HardFault_Handler` 等 10 个核心异常向量统一更名为 `ek_reset_handler`、`ek_nmi_handler`、`ek_hardfault_handler`、`ek_memmanage_handler`、`ek_busfault_handler`、`ek_usagefault_handler`、`ek_svc_handler`、`ek_debugmon_handler`、`ek_pendsv_handler`、`ek_systick_handler`（均默认 `.weak`），ELF 入口同步更新为 `ENTRY(ek_reset_handler)`。

## [7.1.0] - 2026-11-26

### 新增

- **RTOS 工作队列（`workq`）**（`include/ek/os/workq.h`、`src/os/workq.c`）：
  - 支持动态创建 `ek_os_workq_create()`、静态缓冲区创建 `ek_os_workq_create_static()`（含隐藏 `MAGIC` 生命周期标记防 UAF）及 `EK_DEFINE_OS_WORKQ` 静态注册宏（`EK_STATIC_ALLOC_ORDER_OS_WORKQ`），以及 `ek_os_workq_destroy()` 同步停机销毁。
  - 支持工作项与延时工作项初始化 `ek_os_work_init()` / `ek_os_work_delay_init()`、即时提交 `ek_os_workq_submit()`、延时调度 `ek_os_workq_schedule()` / `ek_os_workq_reschedule()`、非阻塞取消 `ek_os_workq_cancel()`、同步取消 `ek_os_workq_cancel_sync()`、栈上栅栏排空 `ek_os_workq_flush()` 及状态查询 `ek_os_work_state()`。
- **内核内置 ISR 工作队列（`EKCFG_OS_ISR_WORKQ`）**：
  - 新增配置项 `EKCFG_OS_ISR_WORKQ`（默认 `0`）、`EKCFG_OS_ISR_WORKQ_PRIO`（默认 `0U`）与 `EKCFG_OS_ISR_WORKQ_STACK`（默认 `1024U`），启用后在 `ek_os_kernel_start()` 自动静态创建 `"isr workq"` 工作线程。
  - 新增 `ek_os_workq_isr()` 句柄查询及两段式中断线程化声明宏 `EK_DEFINE_OS_WORKQ_ISR(irqn, top_fn, bottom_fn)`（上半部在硬中断清硬件标志并返回是否投递，下半部在工作队列线程执行）。
- **线程状态查询**：新增 `ek_os_thread_state()` 获取指定线程的调度状态。

### 变更

- 版本宏更新：`EK_VERSION_MINOR` 0 → 1（`7.1.0`）。
- **自动初始化与静态注册改用链接器 `SORT` 编译/链接期排序**：
  - 新增编译期辅助宏 `_EK_PP_UNPAREN` 与 `EK_PP_PAD2_STR`（支持 `0..99`），将阶段与顺序编码为两位零填充输入段名（`.ek_export_fn.<phase>.<order>`、`.ek_static_alloc.<order>`）。
  - `ek_export_init()` 与 `ek_static_alloc_init()` 直接顺序遍历链接器排布后的段表，移除运行期 `qsort()` 调用与栈上 VLA `items[count]` 拷贝；同步补齐 `cmake/linker/host.ld` 的 `KEEP(*(SORT(.ek_export_fn*)))`。
- **容器静态生命周期统一（隐藏 `MAGIC` 头）**：
  - `ringbuf`（普通 / `spsc`）、`stack`、`snapshot` 控制块新增 `bool mem_owned` 字段与前置隐藏 `MAGIC` 生命周期标记，通过 `EK_*_STATIC_BUF_SIZE(...)` 预留缓冲空间、`ek_*_create_static()` 在调用者缓冲区构造实例，并由 `ek_*_destroy()` 统一释放堆内存或清除静态对象的 `MAGIC` 标记防止 UAF。
  - `evoke` 内部 ISR SPSC FIFO 与 `picothread` 的 `ek_pt_msg_t` 同步迁移至 `create_static()` / `destroy()` 生命周期接口。

### 破坏性变更

- **静态容器构造/销毁接口统一**：移除 `ek_ringbuf_init_static()` / `deinit_static()`、`ek_ringbuf_init_spsc_static()` / `deinit_spsc_static()`、`ek_stack_init_static()` / `deinit_static()`、`ek_snapshot_init_static()` / `deinit_static()`，改用 `ek_*_create_static()` + `ek_*_destroy()`；`EK_DEFINE_RINGBUF` / `EK_DEFINE_RINGBUF_SPSC` / `EK_DEFINE_STACK` / `EK_SNAPSHOT_DEFINE` 声明的句柄由 `*const` 改为可赋值静态指针（在 `ek_static_alloc_init()` 期间完成初始化）。
- **容器无效句柄返回值统一**：`ringbuf` / `ringbuf_spsc` / `stack` / `snapshot` 在传入 `NULL` 或已销毁静态句柄时，读写操作统一返回 `-ENOENT`（`full`/`empty` 返回 `false`，`ek_snapshot_get_unique()` 返回 `0U`）。
- **内部结构体字段精简与调整**：`ek_export_item_t` 仅保留 `fn` 字段，`ek_static_alloc_item_t` 移除 `order` 字段；`ek_pt_msg_t.rb` 由内嵌 `ek_ringbuf_t` 改为 `ek_ringbuf_t *rb` 指针及紧随其后的 `rb_storage[]`。

## [7.0.0] - 2026-11-23

### 新增

- **内置无滴答抢占式 RTOS 内核**（`EKCFG_OS=1`，`include/ek/os/`、`src/os/`、`port/arch/cortexm/context.S`）：
  - 调度与时间抽象：`ek_os_timer_ops_t`（`now` / `set_timeout`）、`ek_os_kernel_start()`、`ek_os_kernel_time()`、`ek_os_kernel_announce_isr()`、`ek_os_kernel_sched_lock/unlock()`、`ek_os_kernel_spin_lock/unlock()`、`ek_os_kernel_current_tid()`、`EK_OS_MSEC()` / `EK_OS_SEC()` / `EK_OS_FOREVER`、`EKCFG_OS_KERNEL_TIMEBASE_HZ`。
  - 线程生命周期管理：`ek_os_thread_create()` / `create_static()` / `EK_DEFINE_OS_THREAD`、`ek_os_thread_exit()`、`ek_os_thread_join()`、`ek_os_thread_yield()`、`ek_os_thread_sleep()`、`ek_os_thread_suspend/resume()`（支持在中断中调用 `resume`）、`ek_os_thread_set_prio/get_prio()`、`ek_os_thread_abort()`；Cortex-M4F 硬件 FPU 上下文保存与恢复及空闲线程 `WFI` 等待。
  - 同步与通信原语（均支持动态与静态创建 / `EK_DEFINE_OS_*`）：信号量（`sem.h`）、支持递归重入与级联优先级继承的互斥量（`mutex.h`）、支持 Wait Morphing 优化的条件变量（`condvar.h`）、周期同步屏障（`barrier.h`）、定长消息队列（`msgq.h`）、零拷贝侵入式 FIFO（`kfifo.h`）。
  - 栈溢出检测与钩子：`EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK`（级别 `1` 边界/对齐检查、级别 `2` 魔数染色哨兵 + `ek_os_thread_stack_high_water_mark()` 高水位查询）、`ek_os_kernel_stackoverflow_hook()` 与 `ek_os_kernel_idle_hook()` 弱钩子。
- **VFS 虚拟文件系统与总线模型**（`EKCFG_VFS=1`，`include/ek/vfs/`、`src/vfs/`）：静态节点池、路径注册/注销/查找、fd 池、`read/write/lseek/ioctl/poll/close` 分发、`ek_vfs_tree_dump()`（支持 `EKCFG_VFS_TREE_DUMP_UTF8`）、标准流 `fd 0/1/2` 预留及 `ek_vfs_bind_fd()` / `ek_vfs_bind_stdio()` 运行期热重定向；`vfs_bus` 总线模型与静态设备树声明宏 `EK_DEFINE_VFS_PATH` / `EK_DEFINE_VFS_BUS` / `EK_DEFINE_VFS_BUS_DEV`。
- **嵌入式命令行解释器 Shell**（`EKCFG_SHELL=1`，`include/ek/shell/`、`src/shell/`）：基于 VFS fd 解耦 IO、`.ek_shell_cmd` 静态命令段（`EK_DEFINE_SHELL_CMD`）与动态命令注册/注销、VT100/ANSI 行编辑快捷键、UTF-8 字符列宽支持（`EKCFG_SHELL_UTF8`）与可选内置命令（`EKCFG_SHELL_BUILTIN_CMDS`：`hello`、`echo`、`tree`、`clear`、`version`、`help`）。
- **硬件架构抽象层与通用 Cortex-M 启动文件**（`EKCFG_ARCH=1`，`include/ek/core/arch.h`、`port/arch/{cortexm,riscv,host}/`、`port/startup/cortexm/startup.S`）：跨平台内存屏障、临界区、`ek_arch_in_isr()`、`ek_arch_idle()`；Cortex-M 支持启动期自动重定向 VTOR 至 SRAM、`ek_arch_irq_install()` / `EK_DEFINE_ARCH_IRQ()`、`EKCFG_ARCH_IRQ_COUNT` 边界校验、`EKLD_VECTOR_ALIGN`（默认 `0x200`）与通用启动汇编（不再依赖厂商 `startup_xxx.s`）。
- **新容器与基础工具**：`bitstream`（比特流读写）、`shared_ptr`（引用计数共享指针）、`compiler.h`（独立编译器属性与内联抽象头）；`list.h` 扩充链表操作 API；`def.h` 新增 `ek_off_t`（`int64_t`）、`__EK_CLEANUP`、`EK_INC_MOD` 软件取模与对齐宏。
- **两阶段 CMake 配置与多构建支持**：`cmake/arch.cmake`、`cmake/platform.cmake`（`ek_platform_prepare()` / `ek_platform_configure()`，支持 `SOC` / `SOC_TARGET` / `BUILD_TYPE`）、`cmake/linker.cmake`（`ek_linker_script()` / `ek_linker_attach()`）、`cmake/picolibc.cmake`（`ek_picolibc_apply()`）；支持 Debug/Release 模式联动（`EK_PLATFORM_DEBUG`、`EK_IS_DEBUG`、`EK_DEBUG_ONLY`、`ek_is_debug()`、`ek_build_mode_str()`）与 Host 原生构建（`ARCH host`、`cmake/gnu-gcc.cmake`、`cmake/linker/host.ld`）。
- **新版标准 IO 接口与配置依赖校验**：`ek/core/io.h` 新增 `EK_IO_STDIN/STDOUT/STDERR`、`ek_io_write/read/putc/getc`、`EKCFG_IO_CONSOLE_PATH` 启动自动绑定及非 VFS 模式 `ek_io_ops_t` / `ek_io_set_ops()`；`conf_internal.h` 新增模块间依赖与互斥编译期校验；`static_alloc.h` 新增 `EK_STATIC_ALLOC_ORDER_*` 初始化顺序常量。

### 变更

- 版本宏更新：`EK_VERSION_MAJOR` 6 → 7（`7.0.0`）。
- TLSF 堆增强：`ek_malloc` / `ek_realloc` / `ek_free` 在 `EKCFG_OS=1` 下自动提供线程安全并在中断上下文安全拒绝；`EKCFG_TLSF_FL_INDEX_MAX` 与 `EKCFG_TLSF_SL_INDEX_COUNT_LOG2` 改为按堆大小自动推导（新增 `EKCFG_HEAP_MAX_POOL_SIZE`）；`EKCFG_STATIC_ALLOC` 默认改为 `1`。
- 自动初始化阶段重构为 `BOOT` / `BOARD` / `COMPONENT` / `APP` 四阶段，新增库内顺序常量 `EK_EXPORT_ORDER_*`（板级顺序常量移由应用工程自行维护）；`ek_arch_redirect_vtor()` 与 `EK_DEFINE_ARCH_IRQ` 在 `BOOT` 阶段自动安装；`ek_io_init()` 排在 `ek_static_alloc_init()` 之后以支持启动期绑定静态 VFS 控制台设备。
- 配置模板与内部校验按模块重组：`ek_conf_template.h` 与 `conf_internal.h` 将子配置收入各模块条件块内；`EKCFG_ASSERT` / `EKCFG_ASSERT_TINY` / `EKCFG_ASSERT_LOG` / `EKCFG_LOG_DEBUG` 默认跟随 Debug/Release 构建模式；`EKCFG_PICOLIBC` / `EKCFG_NEWLIB` 由 CMake `PICOLIBC` 选项派生。
- `port/clib` 与链接脚本改进：`PICOLIBC=ON` 时仅编译 `picolibc_port.c`（独立 `stdin/stdout/stderr` 流并接入 `ek_io_*`），否则仅编译 `newlib_port.c`（`_write/_read` 整块透传并补齐 `_init/_fini/_exit/_kill/_getpid` 弱桩）；`cortexm.ld.S` / `riscv.ld.S` 增加 `EKLD_*` 参数合法性校验，`.vectors` 收集 `.ek_vectors`。
- 默认 `ek_assert_hook` 失败后改为调用 `abort()` 替代 `while (1)` 死循环；优化 `ek_log` 格式化与输出路径减少底层 IO 调用次数。
- 同步更新中英文集成文档 `README.md` 与 `README.en.md`。

### 修复

- 修复 picolibc 链接模板缺失 `__bothinit_array_start` / `__bothinit_array_end` 导致 `.init_array`（含 `ek_export_init()`）被跳过的问题。
- 修复链接模板 `/DISCARD/` 在 newlib/lwprintf 路径下误丢弃 `libc.a` / `libm.a` / `libgcc.a` 的问题，并在 `._user_heap_stack` 补齐 newlib `_sbrk` 所需 `__heap_start` / `__heap_end`。
- 修复 `EK_STATIC_ALLOC_REGISTER` 在 64 位 host 上缺少指针宽度对齐导致段遍历步进错位及启动崩溃的问题。

### 破坏性变更

- **头文件与源文件移除 `ek_` 前缀**：头文件统一为 `include/ek/<模块>/<文件>.h`（如 `#include "ek/core/log.h"`），不再导出扁平子目录 include 路径（头文件保护宏保留 `EK_` 前缀）。
- **CMake 接口替换**：删除 `cmake/ek_config.cmake` / `cmake/ek_linker.cmake` 及全部 `ek_set_*` 函数，改用 `ek_platform_prepare()` 与 `ek_platform_configure()`；`EK_LINKER_AUTO` 改为 `EK_LINKER_MODE`（`auto` / `off`）；`ek_linker_attach()` 的 `BOARD_PATH` 改名为 `BOARD`；Cortex-M 目标须提供 `SOC`（`ek_soc.h`）且不再引入厂商启动汇编；删除未使用的 `TOOLCHAIN_LINK_LIBRARIES`。
- **移除 `ek_port_io_fputc` 弱函数**：改用 VFS `fd 0/1/2`（`EKCFG_VFS=1`，可配 `EKCFG_IO_CONSOLE_PATH`）或非 VFS 模式 `ek_io_set_ops()`（`EKCFG_VFS=0`）。
- **移除旧导出宏与 `EK_LOCK_*` 外部锁宏**：删除 `EK_EXPORT_EARLIEST` / `HARDWARE` / `COMPONENTS` / `USER` 与公开 `EK_EXPORT_LEVEL`（`ek_export_item_t.level` 更名为 `phase`），改用 `EK_EXPORT_BOOT` / `BOARD` / `COMPONENT` / `APP`；移除旧 `EK_LOCK_*` 宏，`EKCFG_OS=1` 转为启用内置 RTOS 内核（并与 `EKCFG_EVOKE` 互斥）。
- **`evoke` 平台回调改为 ops 虚函数表**：移除原弱函数钩子，改为通过 `ek_evoke_ops_t` 传入。
- **枚举命名与断言宏统一**：枚举类型后缀统一由 `_t` 改为 `_e`（`ek_pt_state_e`、`ek_evoke_state_e`、`ek_log_level_e`），不保留兼容别名；移除 `ek_assert_param`，统一使用 `ek_assert`。
- `ek_conf_template.h` 不再定义 `EKCFG_PICOLIBC` / `EKCFG_NEWLIB`；裸机 newlib 需要 syscall 桩时在项目 `ek_conf.h` 中定义 `EKCFG_NEWLIB 1`。

## [6.2.1] - 2026-10-27

### 修复

- 修复 `ek_set_toolchain()` 在已有 CMake 缓存时误报 `must be called before project()`：`CMAKE_PROJECT_NAME` 会在二次 configure 时从缓存预加载，不能用来判断 `project()` 是否已执行。

## [6.2.0] - 2026-10-27

### 新增

- 新增 `ek_set_toolchain()`：按 `PLATFORM` 自动选择 `cmake/gcc-arm-none-eabi.cmake` 或 `cmake/gcc-riscv-none-elf.cmake`，必须在 `project()` 之前调用；顶层工程不再需要传 `-DCMAKE_TOOLCHAIN_FILE`。

## [6.1.1] - 2026-10-27

### 修复

- ARM 工具链仅在未启用 picolibc 时追加 `--specs=nano.specs`；`PICOLIBC=ON` 时由 `cmake/picolibc.cmake` 注入 picolibc specs，父工程无需再复制或修改工具链。

## [6.1.0] - 2026-10-27

### 新增

- 新增 `cmake/picolibc.cmake` 定位模块，按 `PICOLIBC_SPECS` → `PICOLIBC_ROOT` → 工具链自带 → 系统安装（`/usr/lib/picolibc/<triple>`）→ `PICOLIBC_BUILD` → `PICOLIBC_FETCH` 的顺序解析 picolibc，失败时给出可操作的错误提示。
- 新增 `EKCFG_NEWLIB` 与 `port/clib/newlib/newlib_port.c`：为裸机 newlib/nanolibc 提供弱符号 `_write` / `_read` / `_close` / `_fstat` / `_isatty` / `_lseek` / `_sbrk`，BSP 可覆盖。
- `ek_io.h` 的系统 libc 分支补全 `ek_printf` / `ek_vprintf` / `ek_sprintf` / `ek_snprintf` / `ek_vsnprintf` 宏，host 上可以直接使用 glibc，不再强制绑定 picolibc。
- `PICOLIBC_BUILD=ON`：按 `PLATFORM` 自动映射 `-mcpu` / `-mfpu` / `-mfloat-abi`，用 meson + ninja 从 picolibc 官方源码构建，安装到 `<build>/_deps/`。
- `PICOLIBC_FETCH=ON`：按 `PICOLIBC_PLATFORM` 下载预编译包，支持 http(s)、`file://` 和本地路径；下载归档、解压结果带缓存，重复 configure 不会重复下载或解压；支持自动读取 `${URL}.sha256` 校验。
- 新增配置项：`PICOLIBC_PLATFORM`、`PICOLIBC_PREFIX`、`PICOLIBC_SOURCE_DIR`、`PICOLIBC_SOURCE_URL`、`PICOLIBC_SHA256_<platform>`。
- 新增 `scripts/build-picolibc.sh`：单平台打包脚本，支持 ARM、RISC-V、x86_64，产出 `.tar.gz` + `.sha256`，并用生成的 specs 链接最小程序自检。
- 新增 `.github/workflows/picolibc-prebuilt.yml`：手动或每周检查 picolibc 最新版本，矩阵构建 12 个平台并发布到 `picolibc-<version>` Release。
- 新增 `ek_board_template.h` 与 `EK_BOARD_PATH`：板级内存布局（`EKLD_*`）从 `ek_conf.h` 分离，通过独立 `ek_board.h` 提供；库内不包含任何具体板子的配置。
- 新增 `cmake/ek_config.cmake`：`ek_set_conf_file()` / `ek_set_board_file()` / `ek_set_linker_file()` / `ek_set_arch()` / `ek_set_picolibc()` / `ek_set_linker_arch()` / `ek_set_linker_template()`；`ek_set_arch()` 和 `ek_set_picolibc()` 需在 `project()` 之前调用，文件与链接配置需在 `add_subdirectory(ek_platform)` 之前调用。
- 新增 `cmake/ek_linker.cmake` 与 `cmake/linker/cortexm.ld.S`：用 C 预处理器生成链接脚本，自动通过 `INTERFACE_LINK_OPTIONS` / `INTERFACE_LINK_DEPENDS` 注入链接目标；支持 `.ek_export`、`.ek_static_alloc`、TCMRAM、SDRAM0/SDRAM1 段，提供 `EK_LINKER_AUTO` 自动模式和 `ek_linker_attach()` 多目标模式。
- 新增 `cmake/linker/riscv.ld.S`：通用 RISC-V 裸机模板，默认入口 `_start`，保留 `.ek_export`、`.ek_static_alloc` 和 SDRAM0/SDRAM1 段；`EK_LINKER_ARCH` / `PLATFORM` 会自动选择 `cortexm.ld.S` 或 `riscv.ld.S`，`EK_LINKER_TEMPLATE` 仅作显式覆盖。
- 新增 `cmake/gcc-riscv-none-elf.cmake`：支持 `rv32imac` / `rv32imafc` / `rv64imac` / `rv64gc`；`RISCV_TOOLCHAIN_PREFIX` 可指定 xpack 或 GNU 工具链前缀（包含目录和末尾 `-`）。

### 变更

- `PICOLIBC=ON` 时不再依赖仓库内的 `third_party/picolibc`，预编译库和生成头文件不再随仓库分发。
- CMake 不再硬编码 `third_party/picolibc/libs/cortexm/<PLATFORM>` 与 `-lc -lnosys -lm`；有 specs 时使用 `--specs` + 可选的 `--picolibc-prefix`，无 specs 时回退到 `libcrt0` / `libc` / `libm` / `libnosys` 并自动查找 `picolibc.ld`。
- `PICOLIBC_SHA256` 由必填改为可选：未提供时自动尝试 `<URL>.sha256`，仍没有则跳过校验并打印实际哈希。
- 下载包解压目录与源码构建目录分开存放（`_deps/picolibc-fetch-*` / `_deps/picolibc-*`）。
- README 更新 picolibc 定位方式、系统包安装提示、缓存说明和多架构平台表；错误提示补充 Debian/Ubuntu 的 `apt install picolibc-arm-none-eabi`。
- 新增英文版集成文档 `README.en.md`，中英文 README 顶部增加语言切换链接。
- `ek_export_init()` 标记为 `__attribute__((constructor))`，由启动代码的 `__libc_init_array()` 在 `main()` 之前自动调用，使用方不再需要显式调用。
- 链接脚本改由 `ek_platform` 生成，不再需要手写 `.ld`：生成时同时读取 `ek_conf.h`（组件开关）、`ek_conf_internal.h`（默认值）和 `ek_board.h`（内存布局）；`EKCFG_EXPORT` / `EKCFG_STATIC_ALLOC` 关闭时对应段自动省略。
- 生成脚本保留 SDRAM0/SDRAM1 两个可选区域；`SDRAM` 区域更名为 `SDRAM0`，旧 `.sdram_data` 输入段仍映射到 `SDRAM0`，边界符号统一为 `_sdram0_data_start` / `_sdram0_data_end`。

### 修复

- `*_init_static()` / `*_deinit_static()` 不再受 `EKCFG_STATIC_ALLOC` 控制，始终参与编译；该宏现在只控制 `EK_DEFINE_*` / `EK_STATIC_ALLOC_REGISTER` 注册机制。修复 `EKCFG_STATIC_ALLOC=0` 时 `ek_evoke_init()` 调用 `ek_ringbuf_init_spsc_static()` 无法编译的问题，覆盖 ringbuf（普通/SPSC）、stack、snapshot、evoke、picothread（pt/sem/msg）。

### 破坏性变更

- 删除 `third_party/picolibc/`（244 个文件，约 39M）。直接引用该目录的构建脚本需要改用 `PICOLIBC_ROOT` / `PICOLIBC_SPECS` / `PICOLIBC_BUILD` / `PICOLIBC_FETCH`。
- `PICOLIBC=ON` 但系统、工具链、`PICOLIBC_ROOT` 都没有 picolibc，且未开启 `PICOLIBC_BUILD` / `PICOLIBC_FETCH` 时，configure 直接失败。
- `ek_export_init()` 改为 `__attribute__((constructor))` 自动执行；若仍显式调用，会重复执行所有导出项（含 `ek_heap_init()`）。

## [6.0.0] - 2026-10-25

### 新增

- 新增 MIT 许可证文件 `LICENSE`，README 的许可章节同步说明；`third_party/` 下的代码仍遵循各自许可证。

### 变更

- README 重写为集成指南：保留目录结构、集成方式、CMake 配置、链接脚本、配置项和弱函数说明，删除逐模块移植章节。
- 目录结构按模块重组：公共头文件由 `inc/` 移至 `include/ek/`（`core` / `mem` / `container` / `sched` 四个子目录），源文件由 `src/*.c` 同步移入对应模块目录。
- picolibc 适配层由 `src/ek_picolibc_port.c` 移至 `port/clib/picolibc/picolibc_port.c`。
- 库内头文件引用统一为带模块前缀的形式（如 `#include "ek/core/ek_def.h"`）；`EK_INCLUDE_DIRS` 增加 `include/` 根目录，同时保留原有子目录条目以兼容使用方的扁平引用（如 `#include "ek_log.h"`）。
- CMake 工程与 OBJECT 库 target 由 `ek_utils` 更名为 `ek_platform`；源文件列表按模块显式列出，替代 `file(GLOB src/*.c)`。
- 版本宏更新：`EK_VERSION_MAJOR` 5 → 6。

### 破坏性变更

- 头文件路径变更：`inc/ek_def.h` 等 → `include/ek/<module>/<name>.h`。使用方需将 `-I` 指向 `include/`，建议改用 `#include "ek/<module>/<name>.h"`。
- CMake target 更名：`target_link_libraries(<target> PRIVATE ek_utils)` → `ek_platform`。
- 直接引用源文件路径的构建脚本需同步更新：`src/ek_evoke.c` → `src/sched/ek_evoke.c`、`src/ek_heap.c` → `src/mem/ek_heap.c`、`src/ek_picolibc_port.c` → `port/clib/picolibc/picolibc_port.c`。

## [5.0.0] - 2026-10-22

### 变更

- 错误返回体系改为 POSIX errno：所有原返回 `ek_err_t` 的接口改为返回 `int`，成功返回 0（有数量语义时直接返回数量），失败返回负 errno（如 `-EINVAL`、`-ENOSPC`、`-ETIMEDOUT`）。
- 错误传播宏 `EK_ERR_RETURN` / `EK_ERR_GOTO` 移入 `ek_def.h`，改为按返回值 `< 0` 判断。
- 版本宏更新：`EK_VERSION_MAJOR` 4 → 5。
- 容器反查宏从 `ek_list.h` 移至 `ek_def.h`，由 `ek_list_container` 更名为 `EK_CONTAINER_OF`，不再依赖 `EKCFG_LIST`。

### 移除

- 移除 `ek_utils/inc/ek_err.h`：删除 `ek_err_t` 类型、`EK_OK` / `EK_ERR_*` 错误码与 `ek_strerror()`。

### 破坏性变更

- 所有返回错误码的 API 返回类型由 `ek_err_t` 变为 `int`，调用点需改用 `0` / `-E*`（`<errno.h>` 现已由 `ek_def.h` 引入）。
- `ek_static_alloc_get_init_error()` 返回 `int`，成功为 0。
- `ek_pt_t::wait_result` 改为 `int`，取值为 0 或负 errno。
- 移除 `ek_strerror()`，可改用标准 `strerror(-err)`。
- `ek_list_container(ptr, type, member)` 更名为 `EK_CONTAINER_OF(ptr, type, member)`，宏已移至 `ek_def.h`，调用点需改名。

## [4.0.0] - 2026-10-17

### 变更

- 各模块 API 不再使用断言检查入参：参数非法时返回对应错误（`EK_ERR_INVAL`/`NULL`/`false`/直接返回），内存分配失败同样返回错误值
- 模块未初始化、非任务上下文等内部状态检查仍保留断言

### 移除

- 移除句柄指针别名类型，统一改用原始指针类型：
  - `ek_evoke_task_handle_t` → `ek_evoke_task_t *`
  - `ek_evoke_event_handle_t` → `ek_evoke_event_t *`
  - `ek_pt_handle_t` → `ek_pt_t *`
  - `ek_pt_sem_handle_t` → `ek_pt_sem_t *`
  - `ek_pt_msg_handle_t` → `ek_pt_msg_t *`

## [3.1.0] - 2026-10-17

### 新增

- 新增字符串视图模块 `ek_str_view` （`EKCFG_STR_VIEW`，默认关闭)：无动态分配的 C 字符串裁剪模块。

## [3.0.0] - 2026-10-17

### 变更

- `ek_err.h` 将原本用于表达函数正常执行的 `EK_ERR_NONE` 变更为 `EK_OK`

## [2.2.0] - 2026-10-09

### 新增

- `ek_def.h` 新增基础工具宏：`EK_DIV_CEIL(x, div)`（向上取整除法，除数为 0 时安全返回 `x`）、`EK_MAX(v1, v2)`、`EK_MIN(v1, v2)`。
- `EK_CLAMP(val, min, max)` 防止重复求值：内部改用 `__typeof__` 临时变量，各参数仅求值一次。

## [2.1.0] - 2026-08-30

相对 [v2.0.0rc](https://github.com/EmbeddedKitOrg/EK_UTILS/releases/tag/v2.0.0rc) 的正式版本。

### 新增

- 快照数据模块 `ek_snapshot`（`EKCFG_SNAPSHOT`，默认关闭）：单槽快照，生产者以唯一 id（`unique`，0 表示无数据）覆盖写入，消费者随时整块读取最新值；控制块与数据单次分配（柔性数组内联），支持动态创建与 `EK_SNAPSHOT_DEFINE(handle, size)` 静态定义。

### 变更

- 容器静态分配改为 **union 容器**模式：`EK_DEFINE_*` 展开为 union（控制块与数据物理连续），`handle` 从对象变为 `T *const` 指针，用法与动态创建返回值统一（`&handle` → `handle`）；容器结构体的 `data[]` 柔性数组成为唯一数据位置，动态（malloc 尾部）与静态（union 尾部）读写代码零区分。
- 容器结构体删除 `buffer` 字段：`ek_ringbuf_t` / `ek_ringbuf_spsc_t` / `ek_stack_t` / `ek_snapshot_t` / `ek_pt_msg_t` 不再保存数据区指针，读写直接访问 `data[]`，相比 2.0.0rc 每对象减少 4 字节并少一次堆操作。
- `*_init_static()` 签名删除 buffer 参数（数据内嵌于 union，无需外部挂载）：`ek_ringbuf_init_static(rb, item_size, item_amount)`、`ek_ringbuf_init_spsc_static(rb, item_size, amount)`、`ek_stack_init_static(sk, item_size, item_amount)`、`ek_pt_msg_init_static(msg, item_size, item_amount)`、`ek_snapshot_init_static(snapshot, data_size)`。
- `ek_pt_msg_t` 成员重排：`recv_wait` / `send_wait` 在前，`ek_ringbuf_t rb` 置尾，`rb.data` 即消息数据区。
- evoke 内部 ISR FIFO 同步改为 union 容器（对外 API 无变化）。
- 版本宏更新：`EK_VERSION_MINOR` 0 → 1。

### 破坏性变更

从 2.0.0rc 升级必须改调用点，无兼容别名：

- `EK_DEFINE_*` 展开的句柄从对象变为 `const` 指针：所有 `&handle` 用法改为 `handle`。
- 直接访问容器 `.buffer` 字段的代码改为 `data[]`（数据始终紧跟控制头）。
- 静态初始化函数调用的实参需按新签名去除 buffer/storage 实参。
- 依赖 `ek_pt_msg_t` 字段偏移的代码需按新布局（`recv_wait` / `send_wait` / `rb`）调整。

## [2.0.0rc] - 2026-08-14

相对 [v1.2.0](https://github.com/EmbeddedKitOrg/EK_UTILS/releases/tag/v1.2.0) 的预发布版本。包含破坏性 API 变更，请勿当作稳定版依赖。

### 新增

- 静态对象自动注册模块 `ek_static_alloc`（`EKCFG_STATIC_ALLOC`，默认关闭）。`EK_DEFINE_*` 把对象登记到链接器段 `.ek_static_alloc`，由 `ek_static_alloc_init()` 按 `order` 升序初始化；`EKCFG_EXPORT=1` 时经 `EK_EXPORT_COMPONENTS` 在 `ek_export_init()` 中自动调用，否则须在堆初始化之后手动调用。失败时记录首个错误（`ek_static_alloc_get_init_error()`）并继续后续对象。
- 静态定义宏与对应 `*_init_static` / `*_deinit_static`：
  - 容器（order=10）：`EK_DEFINE_STACK(handle, type, amount)`、`EK_DEFINE_RINGBUF(handle, type, amount)`、`EK_DEFINE_RINGBUF_SPSC(handle, type, amount)`
  - 调度对象（order=20）：`EK_DEFINE_PT(handle, cb, prio, arg)`、`EK_DEFINE_PT_SEM(handle, count)`、`EK_DEFINE_PT_MSG(handle, type, amount)`、`EK_DEFINE_EVOKE_TASK(handle, cb, arg)`、`EK_DEFINE_EVOKE_EVENT(handle, init_count)`
- TLSF 索引改为配置宏，无需改第三方源码：`EKCFG_TLSF_FL_INDEX_MAX`（默认 24）、`EKCFG_TLSF_SL_INDEX_COUNT_LOG2`（默认 3）。
- 第三方源码按配置空编译：`third_party/tlsf` 由 `EKCFG_HEAP_TLSF==1` 守卫，`third_party/lwprintf` 由 `EKCFG_IO_LWPRTF==1` 守卫。
- 微线程最低优先级可配：`EKCFG_PT_PRIO_LOWEST`（默认 31，就绪队列档位数为该值 + 1）。
- `ek_io.h` 在非 lwprintf/picolibc 路径下补 `#include <stdio.h>`，方便用户把 `ek_printf` 映射到标准 libc。
- `ek_def.h` 增加软件版本宏：`EK_VERSION_MAJOR` / `EK_VERSION_MINOR` / `EK_VERSION_PATCH`（当前 2.0.0）。

### 变更

- `ek_pt_msg_t.rb` 从 `ek_ringbuf_t *` 改为内嵌 `ek_ringbuf_t`，静态消息队列不再额外声明独立 ringbuf 对象。
- README / `ek_conf_template.h` / `ek_conf_internal.h` 同步静态分配、TLSF 配置宏与 IO 后端说明。

### 破坏性变更

从 v1.2.0 升级必须改调用点，无兼容别名：

- `ek_evoke_task_create(const char *name, ek_evoke_cb_t cb, void *arg)` → `ek_evoke_task_create(ek_evoke_cb_t cb, void *arg)`
- `ek_evoke_event_create(const char *name, uint32_t init)` → `ek_evoke_event_create(uint32_t init)`
- `ek_pt_create(const char *name, ek_pt_cb_t cb, uint8_t prio, void *arg)` → `ek_pt_create(ek_pt_cb_t cb, uint8_t prio, void *arg)`
- `ek_evoke_task` / `ek_evoke_event` / `ek_pt` 去掉 `const char *name` 字段。
- 直接读写 `ek_pt_msg_t.rb` 指针的代码改为使用内嵌 `ek_ringbuf_t`。
- 启用静态分配时，链接脚本必须增加 `.ek_static_alloc` 段（`KEEP(*(SORT(.ek_static_alloc*)))`，符号 `_ek_static_alloc_start` / `_ek_static_alloc_end`）。

[2.0.0rc]: https://github.com/EmbeddedKitOrg/EK_UTILS/compare/v1.2.0...v2.0.0rc
[2.2.0]: https://github.com/EmbeddedKitOrg/EK_UTILS/compare/v2.1.0...v2.2.0
[2.1.0]: https://github.com/EmbeddedKitOrg/EK_UTILS/compare/v2.0.0rc...v2.1.0
[5.0.0]: https://github.com/EmbeddedKitOrg/EK_UTILS/compare/v4.0.0...v5.0.0
[6.1.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v6.0.0...v6.1.0
[6.1.1]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v6.1.0...v6.1.1
[6.2.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v6.1.1...v6.2.0
[6.2.1]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v6.2.0...v6.2.1
[7.0.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v6.2.1...v7.0.0
[7.1.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.0.0...v7.1.0
[7.2.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.1.0...v7.2.0
[7.2.1]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.2.0...v7.2.1
[7.2.2]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.2.1...v7.2.2
[7.3.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.2.2...v7.3.0
[7.4.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.3.0...v7.4.0
[7.4.1]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.4.0...v7.4.1
[7.5.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.4.1...v7.5.0
[7.6.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.5.0...v7.6.0
[7.7.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.6.0...v7.7.0
[7.7.1]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.7.0...v7.7.1
[7.8.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.7.1...v7.8.0
[7.9.0]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.8.0...v7.9.0
[Unreleased]: https://github.com/EmbeddedKitOrg/EK_Platform/compare/v7.9.0...HEAD
