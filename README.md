[English](README.en.md) | 简体中文 | [在线 API 文档](https://embeddedkitorg.github.io/EK_Platform/)

# EmbeddedKit (ek_platform)

> 在线 API 文档（Doxygen）：<https://embeddedkitorg.github.io/EK_Platform/>（也可在库根目录运行 `doxygen Doxyfile` 本地生成 `build/html/index.html`）

面向资源受限 MCU 的轻量级嵌入式 C 基础库（v7），支持裸机与内置 RTOS 两种模式，所有模块均可按需裁剪：

- **`core`**：基础定义、错误处理（`err`）、硬件架构抽象（`arch`）、原子操作（`atomic`）、标准 IO、分级日志、断言、自动初始化导出
- **`mem`**：TLSF 独立命名内存堆、固定块分配器（`slab`）、线性区域分配器（`arena`）、静态对象注册
- **`container`**：链表、动态数组、字符串、字符串视图、环形缓冲区、字节流缓冲区（`streambuf`）、栈、快照、比特流、共享指针
- **`sched`**：事件驱动调度器（`evoke`）、协作式微线程（`picothread`）
- **`os`**：内置无滴答抢占式 RTOS 内核（按 `kernel` / `core` / `sync` / `ipc` 四层划分：通用 Tickless 超时队列、优先级调度与时间片、等待队列、线程、软件定时器、互斥量/优先级继承、条件变量/Wait Morphing、信号量、读写锁、屏障、事件标志组、消息队列、FIFO、工作队列）
- **`dev`**：设备驱动框架、串口、I2C / SPI 总线
- **`vfs`**：虚拟文件系统
- **`shell`**：命令行解释器
- **`boot`**：双槽 Bootloader 与 OTA 镜像校验/写入

## 快速使用（CMake）

### 1. 准备配置文件

```bash
git submodule add https://github.com/EmbeddedKitOrg/EK_Platform.git lib/ek_platform

cp lib/ek_platform/ek_conf_template.h  include/ek_conf.h
cp lib/ek_platform/ek_board_template.h include/ek_board.h
```

- `ek_conf.h`：模块开关与参数配置（未定义的宏自动取默认值；对于 Bootloader 等极小镜像，也可复制 `ek_conf_minimal_template.h`，开启 `EKCFG_MINIMAL=1` 后按白名单裁剪）。
  - **可选交互式 Kconfig（推荐）**：库内提供了按模块拆分的 `Kconfig` 树（`Kconfig`、`port/Kconfig.port`、`src/*/Kconfig.*`）及包装工具 `tools/menuconfig.py`（基于 `esp-idf-kconfig` 的 Textual TUI），可直接可视化选配并生成标准 `ek_conf.h`（完全解耦于构建系统，支持 App 与 Bootloader 各自维护独立 `.config`）：
    ```bash
    # 主工程配置
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config ek.config --out include/ek_conf.h
    # Bootloader 独立配置（可选）
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config boot.config --out include/boot/ek_conf.h
    # 仅校验并无交互生成（CI / 脚本可用）
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config ek.config --out include/ek_conf.h --gen-only --check
    ```
- `ek_board.h`：芯片 Flash/RAM 布局，用于自动生成链接脚本（`host` 构建不需要）。
- `ek_soc.h`（Cortex-M 必需）：自行创建，在其中包含芯片 CMSIS 头文件（如 `#include "gd32f4xx.h"`）。

### 2. 编写 `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.20)

include(${CMAKE_CURRENT_SOURCE_DIR}/lib/ek_platform/cmake/platform.cmake)

# 1. project() 之前：选择架构、picolibc 与默认构建模式
ek_platform_prepare(ARCH cm4 PICOLIBC ON BUILD_TYPE Debug)
set(PICOLIBC_FETCH ON) # 自动下载预编译 picolibc

project(my_app LANGUAGES C ASM)

add_executable(${PROJECT_NAME} src/main.c)

# 2. add_subdirectory(ek_platform) 之前：绑定配置文件与 SoC 依赖
ek_platform_configure(
    CONF "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_conf.h"
    BOARD "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_board.h"
    SOC "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_soc.h"
    SOC_TARGET gd32f4xx_driver # 提供芯片 CMSIS 头文件路径与宏定义的 target
)
add_subdirectory(lib/ek_platform)

target_link_libraries(${PROJECT_NAME} PRIVATE ek_platform gd32f4xx_driver)
```

### 3. 启动、中断与平台适配

- **错误处理与错误指针约定（`ek/core/err.h`）**：
  - 句柄创建类接口（`*_create()` / `*_create_static()` / `ek_str_slice()`）失败时统一返回 `ek_err_ptr(-EXXX)`，调用方须使用 `ek_is_err()` 判错并用 `ek_ptr_err()` 提取负错误码（不可仅用 `if (!ptr)` 判错）；下游句柄操作接口均支持安全拦截 `NULL` 与错误指针。
  - 内存分配类（`ek_malloc` / `ek_heap_alloc` / `ek_slab_alloc` / `ek_arena_alloc*` 等）与简单查找类（`ek_*_find` / `ek_heap_default` 等）保持返回 `NULL`；外置控制块初始化接口直接返回 `int`（`0` 或负 `errno`）。
- **自动初始化**：启用 `EKCFG_EXPORT=1`（默认）时，进入 `main()` 前已自动完成堆、IO、静态对象及 `EK_EXPORT_*` 导出函数的初始化，无需手动调用。
- **内置启动文件与故障 Coredump（Cortex-M）**：默认编译 `port/startup/cortexm/startup.S`（全部核心异常向量统一命名为 `ek_*_handler` 且默认 `.weak`，入口为 `ek_reset_handler`），**请勿再将厂商 `startup_xxx.s` 加入工程**。其中 4 个故障异常（`ek_hardfault_handler` / `ek_memmanage_handler` / `ek_busfault_handler` / `ek_usagefault_handler`）默认通过 `b ek_arch_coredump` 输出寄存器、SCB 故障状态与当前 RTOS 线程信息（按 `IPSR` 自动区分故障类型），应用层可按需单独覆写任一弱函数。需在 `ek_conf.h` 中设置外部中断数 `#define EKCFG_ARCH_IRQ_COUNT (91)`（纯整数，勿加 `U`）。
- **注册外部中断（Cortex-M）**：
  ```c
  EK_DEFINE_ARCH_IRQ(USART0_IRQn, USART0_IRQHandler);          // 静态注册
  ek_arch_irq_install(USART0_IRQn, USART0_IRQHandler);         // 或运行时动态绑定
  EK_DEFINE_OS_WORKQ_ISR(TIMER6_IRQn, top_fn, bottom_fn);      // 或中断线程化注册（EKCFG_OS_ISR_WORKQ=1）
  ```
- **标准 IO 适配（`ek/core/io.h`）**：
  - **开启 VFS（`EKCFG_VFS=1`）**：标准流直接路由到 VFS `fd 0/1/2`；在 `ek_conf.h` 中定义 `#define EKCFG_IO_CONSOLE_PATH "/dev/uart0"` 可在 `ek_io_init()` 启动阶段自动绑定 `stdin/stdout/stderr`，运行期可通过 `ek_vfs_bind_fd()` / `ek_vfs_bind_stdio()` 热重定向。
  - **关闭 VFS（`EKCFG_VFS=0`）**：通过 `ek_io_set_ops(&ops)` 注册 `ek_io_ops_t`（`put_ch` / `get_ch` / `write` / `read`）即可接管 `ek_printf` / `printf`。
- **接入内置 RTOS（`EKCFG_OS=1`）**：实现 `ek_os_timer_ops_t`（`now` 与 `set_timeout`），在定时闹钟中断中调用 `ek_os_kernel_announce_isr()`，并在 `main()` 中通过 `ek_os_kernel_start(&timer_ops)` 启动调度器。BSP 可直接引入 [ek/os/tickless.h](include/ek/os/tickless.h) 提供的内联助手（`ek_os_tickless_t` / `sync_overflow` / `now` / `calc_target` / `is_expired`），将 16/24/32 位硬件计数器零开销扩展为 64 位单调时钟与单次比较闹钟。
- **双槽 Bootloader（`EKCFG_BOOT=1`）**：
  - 在 `ek_board.h` 中将整片 `EKLD_FLASH_*` 替换为 `EKLD_BOOT_*`、`EKLD_SLOT0_*` 与 `EKLD_SLOT1_*` 分区；若备选槽 `SLOT1` 位于普通非 XIP 片外 SPI Flash，可设置 `EKLD_SLOT1_EXTERNAL=1`。
  - **Bootloader 镜像（`EKCFG_BOOT_ROLE=0`）**：在用户代码覆写 `ek_boot_main(void)`，初始化所需外设后组装 `ek_boot_ops_t`（按 `.slot0`/`.slot1` 组合 `ek_boot_flash_ops_t`）并调用 `ek_boot_run(&boot_ops)`。
  - **App 镜像（`EKCFG_BOOT_ROLE=1`）**：通过 `ek_boot_writer_init()` / `ek_boot_writer_write()` / `ek_boot_writer_finish()` 以零静态缓冲、流式分片方式接收 OTA 镜像（`[32B ek_boot_meta_t][image]`）并校验写入 `SLOT1`，随后调用 `ek_arch_reboot()` 重启升级。
- **覆盖弱函数适配硬件**：按需实现同名强函数覆盖默认弱实现：
  ```c
  uint32_t ek_port_log_get_tick(void);                                    // 日志时间戳（EKCFG_OS=1 时默认取 EK_OS_TO_MSEC(ek_os_kernel_time())）
  void ek_assert_hook(const char *file, uint32_t line, const char *expr); // 断言钩子（默认调用 abort()）
  void ek_os_kernel_idle_hook(void);                                      // RTOS 空闲线程钩子
  void ek_os_kernel_stackoverflow_hook(int tid, const char *name);        // RTOS 栈溢出钩子（CHECK > 0）
  void ek_arch_coredump_hook(void);                                       // Cortex-M 故障 Coredump 打印完成后的回调钩子
  void *ek_malloc(size_t size);                                           // EKCFG_HEAP_TLSF=0 时自定义堆
  void *ek_realloc(void *ptr, size_t size);
  void ek_free(void *ptr);
  ```

### 4. 非 CMake 直接集成（可选）

- **Include 路径**：`include/`、`third_party/tlsf/`、`third_party/lwprintf/inc/`，以及 `ek_conf.h`、`ek_soc.h` 所在目录；启用 `EKCFG_OS=1` 时另需将 `src/os/` 加入私有 Include 路径（供 `src/os/{kernel,core,sync,ipc}/*.c` 引用 `os_priv.h`）。
- **源文件**：`src/**/*.c`、`third_party/tlsf/tlsf.c`、`third_party/lwprintf/lwprintf.c`，以及 `port/arch/stub/arch_stub.c` 和对应平台的 `port/arch/<arch>/*`、`port/clib/*`、`port/startup/cortexm/startup.S`。
- **必需编译宏**（C 与 ASM 均需添加）：`-DEK_CONF_PATH="ek_conf.h"`，Cortex-M 还需 `-DEK_SOC_PATH="ek_soc.h"`。

---

## 可配置项

### 1. CMake 配置项

#### `ek_platform_prepare(ARCH <arch> [PICOLIBC ON|OFF] [BUILD_TYPE Debug|Release|RelWithDebInfo|MinSizeRel] [TOOLCHAIN <path>])`

| 参数 / 变量 | 可选值 / 说明 |
|---|---|
| `ARCH` | **ARM**: `cm0`, `cm3`, `cm4`, `cm7`, `cm23`, `cm33`, `cm55`<br>**RISC-V**: `rv32imac`, `rv32imafc`, `rv64imac`, `rv64gc`<br>**Host**: `host`, `x86_64` |
| `PICOLIBC` | `ON` / `OFF`（默认 `OFF`）。开启后可通过以下变量之一指定来源：<br>- `PICOLIBC_FETCH=ON`：自动下载对应架构预编译包（缓存于 `build/_deps`）<br>- `PICOLIBC_BUILD=ON`：使用 meson 从源码构建（仅限 ARM）<br>- `PICOLIBC_ROOT="/path"`：使用本地已安装的 picolibc |
| `BUILD_TYPE` | 可选，默认 `Debug`（命令行 `-DCMAKE_BUILD_TYPE=...` 优先级更高）。自动注入 `EK_PLATFORM_DEBUG` 联动 `EKCFG_DEBUG`、`EKCFG_ASSERT` 与 `EKCFG_LOG_DEBUG` 默认值，业务代码可用 `EK_IS_DEBUG`、`EK_DEBUG_ONLY(...)`、`ek_is_debug()`、`ek_build_mode_str()` |
| `RISCV_TOOLCHAIN_PREFIX` | RISC-V 编译器不在 `PATH` 时指定前缀（如 `/opt/.../bin/riscv-none-elf-`） |

#### `ek_platform_configure(...)`

| 参数 | 是否必需 | 说明 |
|---|---|---|
| `CONF` | 必需 | `ek_conf.h` 路径 |
| `BOARD` | 交叉编译必需 | `ek_board.h` 路径（`LINKER off` 或 `host` 构建可省略） |
| `SOC` | Cortex-M 必需 | `ek_soc.h` 路径 |
| `SOC_TARGET` | Cortex-M 常用 | 向 `ek_platform` 提供芯片 CMSIS 头文件路径与编译宏的 CMake target |
| `LINKER` | 可选 | `auto`（默认自动生成链接脚本）或 `off`（多目标时配合 `ek_linker_attach()` 手动指定） |
| `TEMPLATE` | 可选 | 自定义链接脚本模板路径（默认按架构选用 `cmake/linker/*.ld.S`） |

#### `ek_platform_add_bootloader(...)`

在同工程内创建独立的 Bootloader 可执行目标（自动固定 `EK_PLATFORM_BOOT_ROLE=0` 并生成链接到 `BOOT` 分区的独立链接脚本）。

| 参数 | 是否必需 | 说明 |
|---|---|---|
| `NAME` | 可选 | 目标名称，默认 `bootloader` |
| `CONF` | 可选 | 专用配置文件路径（须命名为 `ek_conf.h`，如 `include/boot/ek_conf.h`；未指定则复用 `EK_CONF_PATH`） |
| `BOARD` / `SOC` / `SOC_TARGET` / `TEMPLATE` | 可选 | 单独覆盖板级/SoC 配置或链接模板；默认复用 `ek_platform_configure()` 的配置 |
| `SOURCES` / `INCLUDE_DIRS` / `LINK_LIBRARIES` / `COMPILE_OPTIONS` / `DEFINES` | 可选 | 传入 Bootloader 专属源码（不含应用层 `main()`）、头文件路径、额外依赖与编译选项 |

#### `ek_platform_pack_image(...)`

为链接到 `SLOT0` 的应用目标挂载 `POST_BUILD` 打包步骤，调用 `tools/mkimage.py` 计算双层 IEEE 802.3 CRC-32 并生成带末尾 32B `ek_boot_meta_t` 的 Intel HEX 与 OTA 固件包。

| 参数 | 是否必需 | 说明 |
|---|---|---|
| `TARGET` | 必需 | 待打包的应用 CMake target（须链接到 `SLOT0`，否则跳过） |
| `VERSION` | 可选 | 镜像版本号（32 位无符号整数，默认 `1`） |
| `OTA` | 可选 | 开关参数：附加输出紧凑 OTA 二进制包 `<OUT_NAME>_ota.bin` |
| `OTA_LAYOUT` | 可选 | OTA 包头尾布局：`meta-first`（默认，`[32B meta][app]`）或 `meta-last` |
| `PLATFORM_TARGET` / `LD_SCRIPT` | 可选 | 获取 `EK_LINKER_SCRIPT` 属性或显式指定 `.ld` 链接脚本以解析 `SLOT0` 范围 |
| `OUT_DIR` / `OUT_NAME` | 可选 | 输出目录与文件前缀（默认分别使用目标输出目录与目标名称） |

### 2. 功能与模块配置 (`ek_conf.h`)

#### 运行环境与基础服务

| 宏 | 默认值 | 说明 |
|---|---|---|
| `EKCFG_MINIMAL` | `0` | 极简预设：`1`=所有可选模块默认关闭，按白名单显式启用（联动关闭 `STATIC_ALLOC` / `EXPORT` / `ERR_NAME` / `ASSERT` / `LOG` / `HEAP_TLSF` / `ARCH_RAM_VECTOR`） |
| `EKCFG_OS` | `0` | `0`=裸机，`1`=启用内置无滴答 RTOS 内核（依赖 `EKCFG_ARCH=1` 与 `EKCFG_LIST=1`，与 `EKCFG_EVOKE` 互斥；提供 `thread`、`timer`、`sem`、`mutex`、`rwlock`、`condvar`、`barrier`、`event`、`msgq`、`fifo`、`workq` 原语） |
| `EKCFG_PICOLIBC` | `1` | `1`=使用 picolibc 适配层（CMake `PICOLIBC` 选项优先级更高；开启时自动关闭 `EKCFG_NEWLIB` 与 `EKCFG_IO_LWPRTF`） |
| `EKCFG_NEWLIB` | `0` | `1`=启用裸机 newlib/nanolibc 系统调用桩（与 `EKCFG_PICOLIBC` 互斥） |
| `EKCFG_IO_LWPRTF` | `0` | `1`=使用内置 lwprintf（启用 `EKCFG_PICOLIBC=1` 时自动强制为 `0` 并由标准 `printf` 接管） |
| `EKCFG_IO_CONSOLE_PATH` | 未定义（可选） | 开启 `EKCFG_VFS=1` 时指定默认控制台设备路径（如 `"/dev/uart0"`），启动时自动绑定 `stdin/stdout/stderr` |
| `EKCFG_STATIC_ALLOC` | `!EKCFG_MINIMAL` | 启用 `EK_DEFINE_*` 静态对象链接器段注册 |
| `EKCFG_EXPORT` | `!EKCFG_MINIMAL` | 启用 `EK_EXPORT_*` 自动初始化机制 |
| `EKCFG_ERR_NAME` | `!EKCFG_MINIMAL` | 启用错误名查询表 `ek_errname()`（关闭时内联返回 `""`） |
| `EKCFG_ASSERT` | `EKCFG_MINIMAL ? 0 : EKCFG_DEBUG` | 启用断言模块（未显式配置时跟随 Debug 模式，极简模式默认关闭；为 `0` 时 `ek_assert()` 直接回退至标准库 `assert()`） |
| `EKCFG_LOG` | `!EKCFG_MINIMAL` | 启用分级日志模块（为 `0` 时 `EK_LOG_*` 为空实现） |
| `EKCFG_ARCH` | `1` | 启用硬件架构抽象层（中断管理、临界区、VTOR 重定向、跳转与重启等） |
| `EKCFG_ARCH_RAM_VECTOR` | `!EKCFG_MINIMAL` | Cortex-M 向量表模式：`1`=通过 `VTOR` 重定位至 SRAM（0 额外开销），`0`=保留在 Flash 并自动启用基于 `IPSR` 的软件查表分发（无 `VTOR` 依赖，上层 `EK_DEFINE_ARCH_IRQ` / `ek_arch_irq_install` 接口不变） |

#### 模块开关（`1`=启用，`0`=关闭）

| 宏 | 默认值 | 说明 |
|---|---|---|
| `EKCFG_SLAB` | `0` | 固定块大小分配器（O(1) 侵入式空闲链表、懒初始化、中断安全） |
| `EKCFG_ARENA` | `0` | 线性区域分配器（O(1) 单向游标对齐分配、reset 与 mark/rewind 回滚） |
| `EKCFG_STR` / `EKCFG_STR_VIEW` | `0` | 动态字符串 / 只读字符串视图 |
| `EKCFG_LIST` | `0` | 侵入式双向循环链表 |
| `EKCFG_VEC` | `0` | 类型安全动态数组 |
| `EKCFG_RINGBUF` / `EKCFG_RINGBUF_SPSC` | `0` | 通用环形缓冲区 / SPSC 无锁环形缓冲区 |
| `EKCFG_STREAMBUF` | `0` | 无锁 SPSC 字节流环形缓冲区（2 的幂容量，支持 DMA 线性区间零拷贝） |
| `EKCFG_STACK` | `0` | 通用栈 |
| `EKCFG_SNAPSHOT` | `0` | 状态快照组件 |
| `EKCFG_BITSTREAM` | `0` | 比特流读写 |
| `EKCFG_SHARED_PTR` | `0` | 引用计数共享指针 |
| `EKCFG_EVOKE` | `0` | 事件驱动协作式调度器（仅裸机，依赖 `EKCFG_LIST` 与 `EKCFG_RINGBUF_SPSC`，与 `EKCFG_OS` 互斥；平台回调通过 `ek_evoke_ops_t` 传入） |
| `EKCFG_PICOTHREAD` | `0` | 协作式微线程（依赖 `EKCFG_LIST`） |
| `EKCFG_PICOTHREAD_SEM` / `MSG` | `0` | 微线程信号量 / 消息队列（依赖 `EKCFG_PICOTHREAD`，消息队列另依赖 `EKCFG_RINGBUF`） |
| `EKCFG_DEV` | `0` | 设备与总线框架（依赖 `EKCFG_LIST=1`，提供 `dev`、`serial`、`i2c_bus`、`spi_bus`；开启 `EKCFG_VFS=1` 时自动挂载至 `/dev/<name>`） |
| `EKCFG_VFS` | `0` | 虚拟文件系统（含 `EK_DEFINE_VFS_PATH` 静态设备节点注册与 `ek_vfs_bind_fd` 标准流绑定） |
| `EKCFG_SHELL` | `0` | 嵌入式命令行解释器（依赖 `EKCFG_VFS=1`，支持静态/动态命令注册、VT100 行编辑与独立命令线程） |
| `EKCFG_BOOT` | `0` | 双槽 Bootloader、双层 CRC-32 校验与 `SLOT1` 流式 OTA 写入接口（依赖 `EKCFG_ARCH=1`） |

#### 模块参数配置

| 宏 | 默认值 | 说明 |
|---|---|---|
| `EKCFG_ARCH_IRQ_COUNT` | 无（ARM 必填） | 外部中断数量，汇编器直接求值，须写为 `(91)` 等纯整数形式（`1..240`） |
| `EKCFG_HEAP_TLSF` | `1` | `1`=使用内置 TLSF 分配器，`0`=自定义 `ek_malloc/free/realloc` |
| `EKCFG_HEAP_SECTION` | 未定义（可选） | 定义后将默认堆内存放入指定链接器段（如 `".heap"` 或 `".tcmram"`） |
| `EKCFG_HEAP_SIZE` | `(4 * 1024)` | 默认堆大小（字节）；TLSF 索引参数在初始化时按堆大小自动计算 |
| `EKCFG_LOG_DEBUG` | `EKCFG_DEBUG` | 启用 DEBUG 级别日志输出（默认跟随 `EKCFG_DEBUG`） |
| `EKCFG_LOG_COLOR` | `1` | 启用 ANSI 颜色日志 |
| `EKCFG_LOG_BUF_SIZE` | `(128)` | 单条日志格式化缓冲区大小（字节） |
| `EKCFG_ASSERT_TINY` | `EKCFG_RELEASE` | `1`=精简断言（不含文件名与表达式字符串），`0`=完整断言（默认 Debug=`0`, Release=`1`） |
| `EKCFG_ASSERT_LOG` | `EKCFG_DEBUG` | 断言失败时输出日志（默认跟随 `EKCFG_DEBUG`） |
| `EKCFG_EVOKE_MIN_DEEPSLEEP_TICK` | `(10)` | evoke 进入深度睡眠的最小空闲 tick 阈值 |
| `EKCFG_PT_PRIO_LOWEST` | `(31)` | 微线程最低优先级数值（`<= 31`，优先级档位数为该值 + 1） |
| `EKCFG_VFS_MAX_FDS` | `(16)` | VFS 最大同时打开文件描述符数（`<= 32`） |
| `EKCFG_VFS_MAX_NODES` | `(30)` | VFS 静态节点池容量 |
| `EKCFG_VFS_NAME_LEN` | `(12)` | VFS 节点名称最大长度（须为 `4` 的倍数） |
| `EKCFG_VFS_TREE_DUMP_UTF8` | `0` | VFS 目录树打印是否使用 UTF-8 制表符 |
| `EKCFG_SHELL_BUF_SIZE` | `(64)` | Shell 行编辑缓冲区大小（字节） |
| `EKCFG_SHELL_PROMPT` | `"ek>"` | Shell 交互提示符 |
| `EKCFG_SHELL_CMD_MAX_ARGS` | `(8)` | 单条 Shell 命令最大参数数量（`argc` 上限） |
| `EKCFG_SHELL_UTF8` | `0` | 是否启用 Shell UTF-8 多字节显示与删除支持 |
| `EKCFG_SHELL_BUILTIN_CMDS` | `0` | 是否启用内置命令总开关；开启后可通过 `EKCFG_SHELL_BUILTIN_{HELLO,ECHO,TREE,CLEAR,VERSION,HELP,PS}` 逐项裁剪（默认全部开启，其中 `PS` 依赖 `EKCFG_OS=1`） |
| `EKCFG_SHELL_CMD_THREAD` | `EKCFG_OS` | 在独立线程中执行 Shell 命令并支持 `Ctrl+C` 打断与阻塞输入流零轮询唤醒（依赖 `EKCFG_OS=1`；独占串口协议命令可通过 `EK_DEFINE_SHELL_CMD_SYNC` 指定同步执行） |
| `EKCFG_SHELL_CMD_THREAD_DYNAMIC` | `0` | 命令线程栈分配方式（`0`=静态缓冲，`1`=动态堆） |
| `EKCFG_SHELL_CMD_THREAD_STACK` | `(2048)` | Shell 命令线程栈大小（字节，须 `>= EKCFG_OS_THREAD_MIN_STACK`） |
| `EKCFG_OS_KERNEL_TIMEBASE_HZ` | `(1000000U)` | RTOS 内核时基频率（Hz） |
| `EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK` | `(0U)` | 栈溢出检测级别：`0`=关闭，`1`=SP 越界/对齐检查，`2`=魔数染色哨兵 + 高水位线统计 |
| `EKCFG_OS_KERNEL_STATS` | `(0)` | 是否启用线程运行时间与 CPU 占用统计（`0`=关闭，`1`=在上下文切换点累计每线程运行耗时，配合 `ek_os_thread_snapshot()` 与 Shell `ps` 命令使用） |
| `EKCFG_OS_KERNEL_TIMESLICE` | `0` | 是否启用同优先级时间片轮转（`0`=关闭，`1`=启用；复用无滴答单次闹钟，无同级竞争者时零额外中断） |
| `EKCFG_OS_KERNEL_TIMESLICE_MS` | `(1U)` | 时间片长度（毫秒，`>= 1`，`EKCFG_OS_KERNEL_TIMESLICE=1` 时生效） |
| `EKCFG_OS_KERNEL_TIMESLICE_PRIO` | `(0U)` | 允许参与轮转的最高优先级阈值（数值 `>=` 此值的线程参与轮转，`0`=全优先级参与；设为更大值可保护高优先级实时线程不被时间片打断） |
| `EKCFG_OS_THREAD_NAME_LEN` | `(16)` | RTOS 线程名最大长度 |
| `EKCFG_OS_THREADS_MAX` | `(16)` | RTOS 最大并发线程数（`<= 64`） |
| `EKCFG_OS_THREAD_MIN_STACK` | `(256)` | RTOS 线程最小栈大小（字节） |
| `EKCFG_OS_THREAD_MIN_PRIO` | `(31U)` | RTOS 线程最低优先级（`< 32`，就绪档位数为该值 + 1） |
| `EKCFG_OS_IDLE_THREAD_STACK` | `(512)` | RTOS 空闲线程栈大小（字节） |
| `EKCFG_OS_ISR_WORKQ` | `0` | 是否启用内核内置 ISR 工作队列（`1`=在 `ek_os_kernel_start()` 自动创建 `"isr workq"` 线程，配合 `EK_DEFINE_OS_WORKQ_ISR` 使用） |
| `EKCFG_OS_ISR_WORKQ_PRIO` | `(0U)` | 内核内置 ISR 工作队列线程优先级 |
| `EKCFG_OS_ISR_WORKQ_STACK` | `(1024U)` | 内核内置 ISR 工作队列线程栈大小（字节） |
| `EKCFG_OS_TLS` | `0` | 是否启用每线程 TLS（`0`=关闭，`1`=启用；支持 C11 `_Thread_local` 与每线程独立 `errno`，自动兼容原生 ELF TLS 与 `--disable-tls` 工具链的 `emutls`） |
| `EKCFG_OS_TLS_STATIC_SIZE` | `(32U)` | `EKCFG_OS_TLS=1` 时静态线程缓冲区（`EK_OS_THREAD_TCB_SIZE`）为原生 TLS 数据块额外预留的字节数 |
| `EKCFG_BOOT_ROLE` | `(0)` | 当前镜像链接与运行角色（CMake 下由 `EK_PLATFORM_BOOT_ROLE` 自动注入：`0`=Bootloader，启用 `ek_boot_run()` / `ek_boot_main()`；`1`=App/`SLOT0`） |
| `EKCFG_BOOT_PROG_ALIGN` | `(4)` | Flash 最小编程对齐字节数（`1..32` 的 2 的幂） |
| `EKCFG_BOOT_XFER_BUF_SIZE` | `(128)` | `ek_boot_run()` 校验/搬运临时缓冲区大小（字节，须 `>= EKCFG_BOOT_PROG_ALIGN` 且同时为 `EKCFG_BOOT_PROG_ALIGN` 与 `4` 的倍数） |
| `EKCFG_POSIX` | `0` | 是否启用 POSIX 兼容适配层（依赖 `EKCFG_OS=1` 与 `picolibc`，自动暴露 `include/posix` 下的 `<pthread.h>` / `<semaphore.h>` 并启用 `<sched.h>` / `<time.h>` POSIX 声明） |
| `EKCFG_POSIX_PTHREAD` | `1` | `EKCFG_POSIX=1` 时启用 POSIX 线程与同步原语（`pthread_*` / `sched_*` 及 `pthread_setname_np` 等常用扩展） |
| `EKCFG_POSIX_PTHREAD_DEFAULT_STACK` | `(2048U)` | `pthread_create()` 默认线程栈大小（字节） |
| `EKCFG_POSIX_PTHREAD_KEYS_MAX` | `(16U)` | `pthread_key_t` 最大线程特有数据键数量（`<= 64`） |
| `EKCFG_POSIX_SEM` | `1` | `EKCFG_POSIX=1` 时启用 POSIX 无名信号量（`<semaphore.h>`） |
| `EKCFG_POSIX_CLOCK` | `1` | `EKCFG_POSIX=1` 时启用 POSIX 时钟与休眠（`clock_*` / `nanosleep` / `sleep` / `usleep`） |
| `EKCFG_POSIX_FS` | `EKCFG_VFS` | `EKCFG_POSIX=1` 且 `EKCFG_VFS=1` 时启用 POSIX 文件 I/O 与多路轮询（`open`/`read`/`write`/`close`/`lseek`/`pread`/`pwrite`/`ioctl`/`fcntl`/`stat`/`fstat`/`access`/`isatty`/`mkdir`/`rmdir`/`poll`） |
| `EKCFG_POSIX_MQUEUE` | `1` | `EKCFG_POSIX=1` 时启用 POSIX 命名消息队列（`<mqueue.h>`：`mq_open`/`close`/`unlink`/`send`/`timedsend`/`receive`/`timedreceive`/`getattr`/`setattr`） |
| `EKCFG_POSIX_MQUEUE_MAX` | `(8U)` | 最大并发命名消息队列数量（`1..32`） |
| `EKCFG_POSIX_MQUEUE_MAX_DESCS` | `(16U)` | 最大同时打开的消息队列描述符数量（`1..64`） |
| `EKCFG_POSIX_MQUEUE_DEFAULT_MAXMSG` | `(8U)` | `mq_open` 未传入 `attr` 时的默认队列深度 |
| `EKCFG_POSIX_MQUEUE_DEFAULT_MSGSIZE` | `(64U)` | `mq_open` 未传入 `attr` 时的默认单条消息字节数 |
| `EKCFG_POSIX_TIMER` | `1` | `EKCFG_POSIX=1` 时启用 POSIX 定时器（`timer_create`/`settime`/`gettime`/`getoverrun`/`delete`，经懒创建 `ek_os_workq` 线程派发 `SIGEV_THREAD`） |
| `EKCFG_POSIX_TIMERS_MAX` | `(16U)` | 最大并发 POSIX 定时器数量（`1..64`） |
| `EKCFG_POSIX_TIMER_WORKQ_STACK` | `(1024U)` | POSIX 定时器 `SIGEV_THREAD` 回调工作线程栈大小（字节） |

### 3. 板级内存布局 (`ek_board.h`)

| 宏 | 说明 |
|---|---|
| `EKLD_FLASH_ORIGIN` / `EKLD_FLASH_LENGTH` | 单区模式（`EKCFG_BOOT=0`）整片 Flash 起始地址与大小 |
| `EKLD_BOOT_ORIGIN` / `EKLD_BOOT_LENGTH` | 双槽模式（`EKCFG_BOOT=1`）Bootloader 分区起始地址与大小 |
| `EKLD_SLOT0_ORIGIN` / `EKLD_SLOT0_LENGTH` | 双槽模式活动应用区 `SLOT0` 起始地址与大小 |
| `EKLD_SLOT1_ORIGIN` / `EKLD_SLOT1_LENGTH` | 双槽模式备选/OTA 升级区 `SLOT1` 起始地址/偏移与大小 |
| `EKLD_SLOT1_EXTERNAL` | `SLOT1` 是否位于片外非 XIP Flash（默认 `0`；设为 `1` 时跳过与片内 `BOOT`/`SLOT0` 的地址重叠校验，且不向链接脚本 `MEMORY` 生成 `SLOT1`） |
| `EKLD_BOOT_HDR_SIZE` | 可选，App 镜像头预留字节数（默认 `0`，须 4 字节对齐且相加后满足向量表对齐） |
| `EKLD_RAM_ORIGIN` / `EKLD_RAM_LENGTH` | 主 RAM 起始地址与大小 |
| `EKLD_TCMRAM_ORIGIN` / `EKLD_TCMRAM_LENGTH` | TCMRAM 起始地址与大小（无则将 `LENGTH` 设为 `0`） |
| `EKLD_SDRAM0_ORIGIN` / `EKLD_SDRAM0_LENGTH` | 外部 SDRAM0 起始地址与大小（无则设为 `0`） |
| `EKLD_SDRAM1_ORIGIN` / `EKLD_SDRAM1_LENGTH` | 外部 SDRAM1 起始地址与大小（无则设为 `0`） |
| `EKLD_STACK_SIZE` / `EKLD_MIN_HEAP_SIZE` | 主栈大小与系统最小堆大小 |

## 第三方依赖

| 库 | 用途 | 许可证 |
|----|------|--------|
| [TLSF](http://tlsf.baisoku.org) v3.1 | 实时内存分配器（O(1) 分配/释放） | BSD-style |
| [lwprintf](https://github.com/MaJerle/lwprintf) | 轻量 printf 实现 | MIT |
| [picolibc](https://github.com/picolibc/picolibc) | 嵌入式 C 标准库 | BSD |

## 许可

本项目原创代码采用 MIT 许可证，见 [LICENSE](LICENSE)。`third_party/` 下的代码遵循各自许可证。
