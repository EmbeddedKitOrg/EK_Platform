English | [简体中文](README.md) | [Online API Docs](https://embeddedkitorg.github.io/EK_Platform/)

# EmbeddedKit (ek_platform)

> Online API Documentation (Doxygen): <https://embeddedkitorg.github.io/EK_Platform/> (or run `doxygen Doxyfile` at the library root to build `build/html/index.html` locally)

A lightweight embedded C foundation library (v7) for resource-constrained MCUs, supporting both bare-metal and built-in RTOS modes with compile-time module selection:

- **`core`**: Common definitions, error helpers (`err`), architecture abstraction (`arch`), atomics (`atomic`), standard I/O, leveled logging, assertions, auto-initialization
- **`mem`**: TLSF independent named heaps, fixed-block allocator (`slab`), linear arena allocator (`arena`), static object registration
- **`container`**: Intrusive list, vector, string, string view, ring buffer, byte stream buffer (`streambuf`), stack, snapshot, bitstream, shared pointer
- **`sched`**: Event-driven scheduler (`evoke`), cooperative microthreads (`picothread`)
- **`os`**: Built-in tickless preemptive RTOS kernel (layered into `kernel` / `core` / `sync` / `ipc`: generic tickless timeout queue, priority scheduler & time-slicing, wait queues, threads, software timers, mutexes with priority inheritance, condvars with wait morphing, semaphores, rwlocks, barriers, event flags, message queues, FIFO, work queues)
- **`dev`**: Device framework, serial, I2C / SPI bus
- **`vfs`**: Virtual File System
- **`shell`**: Command-line Shell
- **`boot`**: Dual-slot Bootloader and OTA image verification/writing

## Quick Start (CMake)

### 1. Prepare Configuration Files

```bash
git submodule add https://github.com/EmbeddedKitOrg/EK_Platform.git lib/ek_platform

cp lib/ek_platform/ek_conf_template.h  include/ek_conf.h
cp lib/ek_platform/ek_board_template.h include/ek_board.h
```

- `ek_conf.h`: Module switches and parameter settings (undefined macros automatically fall back to defaults; for ultra-compact images such as Bootloaders, copy `ek_conf_minimal_template.h` to set `EKCFG_MINIMAL=1` and enable modules on a whitelist).
  - **Optional Interactive Kconfig (Recommended)**: A modular `Kconfig` tree (`Kconfig`, `port/Kconfig.port`, `src/*/Kconfig.*`) and wrapper script `tools/menuconfig.py` (powered by `esp-idf-kconfig`'s Textual TUI) are included to configure options interactively and generate standard `ek_conf.h` files. It stays decoupled from the build system and supports separate `.config` files for the Application and Bootloader:
    ```bash
    # Application configuration
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config ek.config --out include/ek_conf.h
    # Separate Bootloader configuration (optional)
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config boot.config --out include/boot/ek_conf.h
    # Non-interactive validation & generation (for CI / scripts)
    uv run --with esp-idf-kconfig python3 lib/ek_platform/tools/menuconfig.py --config ek.config --out include/ek_conf.h --gen-only --check
    ```
- `ek_board.h`: Chip Flash/RAM layout used to auto-generate the linker script (not needed for `host` builds).
- `ek_soc.h` (required for Cortex-M): Create this file and include your chip's CMSIS header (e.g., `#include "gd32f4xx.h"`).

### 2. Write `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.20)

include(${CMAKE_CURRENT_SOURCE_DIR}/lib/ek_platform/cmake/platform.cmake)

# 1. Before project(): select architecture, picolibc, and default build type
ek_platform_prepare(ARCH cm4 PICOLIBC ON BUILD_TYPE Debug)
set(PICOLIBC_FETCH ON) # Automatically download prebuilt picolibc

project(my_app LANGUAGES C ASM)

add_executable(${PROJECT_NAME} src/main.c)

# 2. Before add_subdirectory(ek_platform): bind config files and SoC target
ek_platform_configure(
    CONF "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_conf.h"
    BOARD "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_board.h"
    SOC "${CMAKE_CURRENT_SOURCE_DIR}/include/ek_soc.h"
    SOC_TARGET gd32f4xx_driver # Target providing chip CMSIS include paths and compile definitions
)
add_subdirectory(lib/ek_platform)

target_link_libraries(${PROJECT_NAME} PRIVATE ek_platform gd32f4xx_driver)
```

### 3. Startup, Interrupts, and Platform Hooks

- **Error Handling & Error-Pointer Convention (`ek/core/err.h`)**:
  - Handle creation APIs (`*_create()`, `*_create_static()`, `ek_str_slice()`) return `ek_err_ptr(-EXXX)` on failure; callers must check with `ek_is_err()` and extract the negative errno via `ek_ptr_err()` (do not check with `if (!ptr)` alone). Downstream handle APIs safely reject both `NULL` and error pointers.
  - Allocation APIs (`ek_malloc`, `ek_heap_alloc`, `ek_slab_alloc`, `ek_arena_alloc*`, etc.) and simple lookup APIs (`ek_*_find`, `ek_heap_default`, etc.) continue to return `NULL`; caller-owned control-block initializers return `int` (`0` or negative `errno`).
- **Auto-initialization**: When `EKCFG_EXPORT=1` (default), the heap, IO, static objects, and `EK_EXPORT_*` functions are initialized automatically before `main()`. Do not call them manually.
- **Built-in Startup & Fault Coredump (Cortex-M)**: Compiles `port/startup/cortexm/startup.S` by default (all core exception vectors are uniformly named `ek_*_handler` with `.weak` linkage, entry point `ek_reset_handler`); **do not add the vendor `startup_xxx.s` to your project**. The four fault handlers (`ek_hardfault_handler` / `ek_memmanage_handler` / `ek_busfault_handler` / `ek_usagefault_handler`) branch to `ek_arch_coredump` by default to dump registers, SCB fault status, and the current RTOS thread (automatically identifying the fault via `IPSR`), and any individual handler can be overridden by application code. Set the external interrupt count in `ek_conf.h` via `#define EKCFG_ARCH_IRQ_COUNT (91)` (plain integer expression, no `U` suffix).
- **Register External Interrupts (Cortex-M)**:
  ```c
  EK_DEFINE_ARCH_IRQ(USART0_IRQn, USART0_IRQHandler);          // Static registration
  ek_arch_irq_install(USART0_IRQn, USART0_IRQHandler);         // Or dynamic runtime binding
  EK_DEFINE_OS_WORKQ_ISR(TIMER6_IRQn, top_fn, bottom_fn);      // Or threaded ISR (EKCFG_OS_ISR_WORKQ=1)
  ```
- **Standard I/O Adaptation (`ek/core/io.h`)**:
  - **With VFS (`EKCFG_VFS=1`)**: Standard streams route directly to VFS `fd 0/1/2`. Defining `#define EKCFG_IO_CONSOLE_PATH "/dev/uart0"` in `ek_conf.h` automatically binds `stdin/stdout/stderr` during `ek_io_init()`, and streams can be hot-rebound at runtime via `ek_vfs_bind_fd()` / `ek_vfs_bind_stdio()`.
  - **Without VFS (`EKCFG_VFS=0`)**: Register an `ek_io_ops_t` table (`put_ch` / `get_ch` / `write` / `read`) via `ek_io_set_ops(&ops)` to handle `ek_printf` / `printf`.
- **Built-in RTOS Integration (`EKCFG_OS=1`)**: Implement `ek_os_timer_ops_t` (`now` and `set_timeout`), call `ek_os_kernel_announce_isr()` from your hardware timer alarm ISR, and start the scheduler with `ek_os_kernel_start(&timer_ops)` in `main()`. BSPs can include [ek/os/tickless.h](include/ek/os/tickless.h) (`ek_os_tickless_t`, `sync_overflow`, `now`, `calc_target`, `is_expired`) to extend any 16/24/32-bit up-counting hardware timer into a 64-bit monotonic clock and one-shot compare alarm with zero overhead.
- **Dual-Slot Bootloader (`EKCFG_BOOT=1`)**:
  - Replace the single-region `EKLD_FLASH_*` macros in `ek_board.h` with `EKLD_BOOT_*`, `EKLD_SLOT0_*`, and `EKLD_SLOT1_*`; set `EKLD_SLOT1_EXTERNAL=1` when `SLOT1` resides on external non-XIP SPI Flash.
  - **Bootloader Image (`EKCFG_BOOT_ROLE=0`)**: Override `ek_boot_main(void)`, initialize required peripherals, assemble `ek_boot_ops_t` (composing per-slot `ek_boot_flash_ops_t` via `.slot0`/`.slot1`), and call `ek_boot_run(&boot_ops)`.
  - **Application Image (`EKCFG_BOOT_ROLE=1`)**: Stream incoming OTA images (`[32B ek_boot_meta_t][image]`) into `SLOT1` with zero static RAM via `ek_boot_writer_init()` / `ek_boot_writer_write()` / `ek_boot_writer_finish()`, then trigger `ek_arch_reboot()`.
- **Override Weak Functions for Hardware Adaptation**: Define strong functions with the same name as needed:
  ```c
  uint32_t ek_port_log_get_tick(void);                                    // Log timestamp (defaults to EK_OS_TO_MSEC(ek_os_kernel_time()) when EKCFG_OS=1)
  void ek_assert_hook(const char *file, uint32_t line, const char *expr); // Assertion hook (calls abort() by default)
  void ek_os_kernel_idle_hook(void);                                      // RTOS idle thread hook
  void ek_os_kernel_stackoverflow_hook(int tid, const char *name);        // RTOS stack overflow hook (CHECK > 0)
  void ek_arch_coredump_hook(void);                                       // Cortex-M fault Coredump post-dump callback hook
  void *ek_malloc(size_t size);                                           // Custom heap when EKCFG_HEAP_TLSF=0
  void *ek_realloc(void *ptr, size_t size);
  void ek_free(void *ptr);
  ```

### 4. Direct Source Integration without CMake (Optional)

- **Include Paths**: `include/`, `third_party/tlsf/`, `third_party/lwprintf/inc/`, plus the directories containing `ek_conf.h` and `ek_soc.h`; when `EKCFG_OS=1`, also add `src/os/` as a private include path so `src/os/{kernel,core,sync,ipc}/*.c` can locate `os_priv.h`.
- **Sources**: `src/**/*.c`, `third_party/tlsf/tlsf.c`, `third_party/lwprintf/lwprintf.c`, `port/arch/stub/arch_stub.c`, and the matching `port/arch/<arch>/*`, `port/clib/*`, and `port/startup/cortexm/startup.S`.
- **Required Compile Definitions** (for both C and ASM): `-DEK_CONF_PATH="ek_conf.h"`, plus `-DEK_SOC_PATH="ek_soc.h"` on Cortex-M.

---

## Configuration Reference

### 1. CMake Options

#### `ek_platform_prepare(ARCH <arch> [PICOLIBC ON|OFF] [BUILD_TYPE Debug|Release|RelWithDebInfo|MinSizeRel] [TOOLCHAIN <path>])`

| Argument / Variable | Values / Description |
|---|---|
| `ARCH` | **ARM**: `cm0`, `cm3`, `cm4`, `cm7`, `cm23`, `cm33`, `cm55`<br>**RISC-V**: `rv32imac`, `rv32imafc`, `rv64imac`, `rv64gc`<br>**Host**: `host`, `x86_64` |
| `PICOLIBC` | `ON` / `OFF` (default `OFF`). When enabled, select the source via one of:<br>- `PICOLIBC_FETCH=ON`: Automatically download the prebuilt package (cached under `build/_deps`)<br>- `PICOLIBC_BUILD=ON`: Build from source with meson (ARM only)<br>- `PICOLIBC_ROOT="/path"`: Use a locally installed picolibc |
| `BUILD_TYPE` | Optional, defaults to `Debug` (CLI `-DCMAKE_BUILD_TYPE=...` takes precedence). Injects `EK_PLATFORM_DEBUG` to drive `EKCFG_DEBUG`, `EKCFG_ASSERT`, and `EKCFG_LOG_DEBUG` defaults; application code can use `EK_IS_DEBUG`, `EK_DEBUG_ONLY(...)`, `ek_is_debug()`, and `ek_build_mode_str()` |
| `RISCV_TOOLCHAIN_PREFIX` | Toolchain prefix when the RISC-V compiler is not in `PATH` (e.g., `/opt/.../bin/riscv-none-elf-`) |

#### `ek_platform_configure(...)`

| Argument | Required | Description |
|---|---|---|
| `CONF` | Yes | Path to `ek_conf.h` |
| `BOARD` | Cross builds | Path to `ek_board.h` (optional when `LINKER off` or building for `host`) |
| `SOC` | Cortex-M | Path to `ek_soc.h` |
| `SOC_TARGET` | Cortex-M | CMake target providing chip CMSIS include paths and compile definitions to `ek_platform` |
| `LINKER` | Optional | `auto` (default, auto-generates linker script) or `off` (attach per target with `ek_linker_attach()`) |
| `TEMPLATE` | Optional | Custom linker script template path (defaults to `cmake/linker/*.ld.S` by architecture) |

#### `ek_platform_add_bootloader(...)`

Create a standalone Bootloader executable target in the same CMake project (automatically pins `EK_PLATFORM_BOOT_ROLE=0` and generates an independent linker script targeting the `BOOT` region).

| Argument | Required | Description |
|---|---|---|
| `NAME` | Optional | Target name; defaults to `bootloader` |
| `CONF` | Optional | Dedicated config header path (must be named `ek_conf.h`, e.g. `include/boot/ek_conf.h`; falls back to `EK_CONF_PATH`) |
| `BOARD` / `SOC` / `SOC_TARGET` / `TEMPLATE` | Optional | Override board/SoC settings or linker template; inherits `ek_platform_configure()` settings by default |
| `SOURCES` / `INCLUDE_DIRS` / `LINK_LIBRARIES` / `COMPILE_OPTIONS` / `DEFINES` | Optional | Bootloader-specific sources (excluding app `main()`), include directories, extra libraries, and compile flags |

#### `ek_platform_pack_image(...)`

Attach a `POST_BUILD` step to a `SLOT0`-linked application target that invokes `tools/mkimage.py` to compute dual-layer IEEE 802.3 CRC-32 and emit a signed Intel HEX and optional OTA binary with a 32-byte `ek_boot_meta_t`.

| Argument | Required | Description |
|---|---|---|
| `TARGET` | Yes | Application CMake target to package (must link into `SLOT0`; skipped otherwise) |
| `VERSION` | Optional | Image version (unsigned 32-bit integer; defaults to `1`) |
| `OTA` | Optional | Flag argument: also emit compact OTA binary `<OUT_NAME>_ota.bin` |
| `OTA_LAYOUT` | Optional | OTA image layout: `meta-first` (default, `[32B meta][app]`) or `meta-last` |
| `PLATFORM_TARGET` / `LD_SCRIPT` | Optional | Read `EK_LINKER_SCRIPT` property from platform target or pass `.ld` path explicitly to parse `SLOT0` bounds |
| `OUT_DIR` / `OUT_NAME` | Optional | Output directory and stem name (default to the target's output directory and target name) |

### 2. Feature & Module Macros (`ek_conf.h`)

#### Runtime Environment & Core Services

| Macro | Default | Description |
|---|---|---|
| `EKCFG_MINIMAL` | `0` | Minimal preset: `1`=disable optional modules by default and enable via whitelist (also defaults `STATIC_ALLOC` / `EXPORT` / `ERR_NAME` / `ASSERT` / `LOG` / `HEAP_TLSF` / `ARCH_RAM_VECTOR` to `0`) |
| `EKCFG_OS` | `0` | `0`=bare-metal, `1`=enable built-in tickless RTOS kernel (requires `EKCFG_ARCH=1` and `EKCFG_LIST=1`; mutually exclusive with `EKCFG_EVOKE`; provides `thread`, `timer`, `sem`, `mutex`, `rwlock`, `condvar`, `barrier`, `event`, `msgq`, `fifo`, `workq`) |
| `EKCFG_PICOLIBC` | `1` | `1`=use picolibc adaptation layer (overridden by CMake `PICOLIBC`; forces `EKCFG_NEWLIB=0` and `EKCFG_IO_LWPRTF=0` when enabled) |
| `EKCFG_NEWLIB` | `0` | `1`=enable bare-metal newlib/nanolibc syscall stubs (mutually exclusive with `EKCFG_PICOLIBC`) |
| `EKCFG_IO_LWPRTF` | `0` | `1`=use built-in lwprintf (forced to `0` when `EKCFG_PICOLIBC=1`, delegating to standard `printf`) |
| `EKCFG_IO_CONSOLE_PATH` | Undefined (optional) | When `EKCFG_VFS=1`, specifies the default console device path (e.g., `"/dev/uart0"`) to auto-bind `stdin/stdout/stderr` on boot |
| `EKCFG_STATIC_ALLOC` | `!EKCFG_MINIMAL` | Enable `EK_DEFINE_*` static object linker-section registration |
| `EKCFG_EXPORT` | `!EKCFG_MINIMAL` | Enable `EK_EXPORT_*` auto-initialization mechanism |
| `EKCFG_ERR_NAME` | `!EKCFG_MINIMAL` | Enable error-name lookup table `ek_errname()` (inlines to `""` when `0`) |
| `EKCFG_ASSERT` | `EKCFG_MINIMAL ? 0 : EKCFG_DEBUG` | Enable assertion module (follows `EKCFG_DEBUG` by default, disabled under minimal preset; when `0`, `ek_assert()` falls back to standard `assert()`) |
| `EKCFG_LOG` | `!EKCFG_MINIMAL` | Enable leveled logging module (when `0`, `EK_LOG_*` compile to no-ops) |
| `EKCFG_ARCH` | `1` | Enable hardware architecture abstraction layer (IRQ management, critical sections, VTOR redirection, jump, and reboot) |
| `EKCFG_ARCH_RAM_VECTOR` | `!EKCFG_MINIMAL` | Cortex-M vector mode: `1`=relocate vector table to SRAM via `VTOR` (zero overhead), `0`=keep vector table in Flash and dispatch external IRQs via an `IPSR` software table (no `VTOR` required; same `EK_DEFINE_ARCH_IRQ` / `ek_arch_irq_install` APIs) |

#### Module Switches (`1`=enable, `0`=disable)

| Macro | Default | Description |
|---|---|---|
| `EKCFG_SLAB` | `0` | Fixed-size block allocator (O(1) intrusive free list, lazy init, ISR-safe) |
| `EKCFG_ARENA` | `0` | Linear arena allocator (O(1) bump-pointer aligned alloc, reset, and mark/rewind) |
| `EKCFG_STR` / `EKCFG_STR_VIEW` | `0` | Dynamic string / Read-only string view |
| `EKCFG_LIST` | `0` | Intrusive doubly circular linked list |
| `EKCFG_VEC` | `0` | Type-safe dynamic array |
| `EKCFG_RINGBUF` / `EKCFG_RINGBUF_SPSC` | `0` | General ring buffer / SPSC lock-free ring buffer |
| `EKCFG_STREAMBUF` | `0` | Lock-free SPSC byte stream ring buffer (power-of-two capacity, DMA linear zero-copy helpers) |
| `EKCFG_STACK` | `0` | General stack |
| `EKCFG_SNAPSHOT` | `0` | State snapshot component |
| `EKCFG_BITSTREAM` | `0` | Bitstream reader/writer |
| `EKCFG_SHARED_PTR` | `0` | Reference-counted shared pointer |
| `EKCFG_EVOKE` | `0` | Event-driven cooperative scheduler (bare-metal only; requires `EKCFG_LIST` and `EKCFG_RINGBUF_SPSC`, mutually exclusive with `EKCFG_OS`; hooks supplied via `ek_evoke_ops_t`) |
| `EKCFG_PICOTHREAD` | `0` | Cooperative microthreads (requires `EKCFG_LIST`) |
| `EKCFG_PICOTHREAD_SEM` / `MSG` | `0` | Microthread semaphore / message queue (requires `EKCFG_PICOTHREAD`; message queue also requires `EKCFG_RINGBUF`) |
| `EKCFG_DEV` | `0` | Device & bus framework (requires `EKCFG_LIST=1`; provides `dev`, `serial`, `i2c_bus`, `spi_bus`; auto-mounts `/dev/<name>` when `EKCFG_VFS=1`) |
| `EKCFG_VFS` | `0` | Virtual File System (includes `EK_DEFINE_VFS_PATH` static device node registration and `ek_vfs_bind_fd` stdio binding) |
| `EKCFG_SHELL` | `0` | Embedded command-line Shell (requires `EKCFG_VFS=1`; static/dynamic commands, VT100 editing, and threaded execution) |
| `EKCFG_BOOT` | `0` | Dual-slot Bootloader, dual-layer CRC-32 verification, and streaming `SLOT1` OTA writer API (requires `EKCFG_ARCH=1`) |

#### Module Parameters

| Macro | Default | Description |
|---|---|---|
| `EKCFG_ARCH_IRQ_COUNT` | None (required on ARM) | External IRQ count (`1..240`); evaluated by assembler, must be a plain integer like `(91)` |
| `EKCFG_HEAP_TLSF` | `1` | `1`=use built-in TLSF allocator, `0`=custom `ek_malloc/free/realloc` |
| `EKCFG_HEAP_SECTION` | Undefined (optional) | When defined, places the default heap in the specified linker section (e.g., `".heap"` or `".tcmram"`) |
| `EKCFG_HEAP_SIZE` | `(4 * 1024)` | Default heap size in bytes; TLSF index parameters are auto-computed at init time |
| `EKCFG_LOG_DEBUG` | `EKCFG_DEBUG` | Enable DEBUG-level log output (follows `EKCFG_DEBUG` by default) |
| `EKCFG_LOG_COLOR` | `1` | Enable ANSI color output in logs |
| `EKCFG_LOG_BUF_SIZE` | `(128)` | Single-line log formatting buffer size in bytes |
| `EKCFG_ASSERT_TINY` | `EKCFG_RELEASE` | `1`=compact assertion (omits file name and expression string), `0`=full assertion (`Debug=0`, `Release=1` by default) |
| `EKCFG_ASSERT_LOG` | `EKCFG_DEBUG` | Output log message on assertion failure (follows `EKCFG_DEBUG` by default) |
| `EKCFG_EVOKE_MIN_DEEPSLEEP_TICK` | `(10)` | Minimum idle ticks before evoke enters deep sleep |
| `EKCFG_PT_PRIO_LOWEST` | `(31)` | Lowest microthread priority value (`<= 31`; priority levels = value + 1) |
| `EKCFG_VFS_MAX_FDS` | `(16)` | Maximum simultaneously open VFS file descriptors (`<= 32`) |
| `EKCFG_VFS_MAX_NODES` | `(30)` | VFS static node pool capacity |
| `EKCFG_VFS_NAME_LEN` | `(12)` | Maximum VFS node name length (must be a multiple of `4`) |
| `EKCFG_VFS_TREE_DUMP_UTF8` | `0` | Use UTF-8 box-drawing characters when dumping VFS directory tree |
| `EKCFG_SHELL_BUF_SIZE` | `(64)` | Shell line-editing buffer size in bytes |
| `EKCFG_SHELL_PROMPT` | `"ek>"` | Shell interactive prompt string |
| `EKCFG_SHELL_CMD_MAX_ARGS` | `(8)` | Maximum argument count (`argc` limit) per Shell command |
| `EKCFG_SHELL_UTF8` | `0` | Enable UTF-8 multibyte width and editing support in Shell |
| `EKCFG_SHELL_BUILTIN_CMDS` | `0` | Master switch for built-in Shell commands; when enabled, each command can be toggled via `EKCFG_SHELL_BUILTIN_{HELLO,ECHO,TREE,CLEAR,VERSION,HELP,PS}` (all default to `1`; `PS` requires `EKCFG_OS=1`) |
| `EKCFG_SHELL_CMD_THREAD` | `EKCFG_OS` | Run Shell commands in a dedicated thread with `Ctrl+C` cancellation and zero-polling wakeup for blocking input fds (requires `EKCFG_OS=1`; commands needing exclusive serial I/O can use `EK_DEFINE_SHELL_CMD_SYNC`) |
| `EKCFG_SHELL_CMD_THREAD_DYNAMIC` | `0` | Command thread stack allocation (`0`=static buffer, `1`=dynamic heap) |
| `EKCFG_SHELL_CMD_THREAD_STACK` | `(2048)` | Shell command thread stack size in bytes (must be `>= EKCFG_OS_THREAD_MIN_STACK`) |
| `EKCFG_OS_KERNEL_TIMEBASE_HZ` | `(1000000U)` | RTOS kernel timebase frequency in Hz |
| `EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK` | `(0U)` | Stack overflow check level: `0`=off, `1`=SP bounds/alignment check, `2`=magic canary paint + high-water-mark tracking |
| `EKCFG_OS_KERNEL_STATS` | `(0)` | Enable per-thread runtime and CPU usage statistics (`0`=off, `1`=accumulate per-thread runtime on context switches, used with `ek_os_thread_snapshot()` and Shell `ps`) |
| `EKCFG_OS_KERNEL_TIMESLICE` | `0` | Enable equal-priority round-robin time-slicing (`0`=off, `1`=on; shares the tickless one-shot alarm with zero extra interrupts when uncontended) |
| `EKCFG_OS_KERNEL_TIMESLICE_MS` | `(1U)` | Time-slice duration in milliseconds (`>= 1`, active when `EKCFG_OS_KERNEL_TIMESLICE=1`) |
| `EKCFG_OS_KERNEL_TIMESLICE_PRIO` | `(0U)` | Highest priority eligible for time-slicing (threads with priority `>=` this threshold participate; `0`=all priorities, higher values protect real-time threads) |
| `EKCFG_OS_THREAD_NAME_LEN` | `(16)` | Maximum RTOS thread name length |
| `EKCFG_OS_THREADS_MAX` | `(16)` | Maximum concurrent RTOS threads (`<= 64`) |
| `EKCFG_OS_THREAD_MIN_STACK` | `(256)` | Minimum RTOS thread stack size in bytes |
| `EKCFG_OS_THREAD_MIN_PRIO` | `(31U)` | Lowest RTOS thread priority (`< 32`; priority levels = value + 1) |
| `EKCFG_OS_IDLE_THREAD_STACK` | `(512)` | RTOS idle thread stack size in bytes |
| `EKCFG_OS_ISR_WORKQ` | `0` | Enable built-in kernel ISR work queue (`1`=auto-creates `"isr workq"` thread on `ek_os_kernel_start()`, used with `EK_DEFINE_OS_WORKQ_ISR`) |
| `EKCFG_OS_ISR_WORKQ_PRIO` | `(0U)` | Built-in kernel ISR work queue thread priority |
| `EKCFG_OS_ISR_WORKQ_STACK` | `(1024U)` | Built-in kernel ISR work queue thread stack size in bytes |
| `EKCFG_OS_TLS` | `0` | Enable per-thread TLS (`0`=off, `1`=on; supports C11 `_Thread_local` and per-thread `errno`, compatible with both native ELF TLS and `--disable-tls` `emutls` toolchains) |
| `EKCFG_OS_TLS_STATIC_SIZE` | `(32U)` | Extra bytes reserved in static thread buffers (`EK_OS_THREAD_TCB_SIZE`) for native TLS data when `EKCFG_OS_TLS=1` |
| `EKCFG_BOOT_ROLE` | `(0)` | Image link/runtime role (auto-injected from `EK_PLATFORM_BOOT_ROLE` in CMake: `0`=Bootloader, enables `ek_boot_run()` / `ek_boot_main()`; `1`=App/`SLOT0`) |
| `EKCFG_BOOT_PROG_ALIGN` | `(4)` | Minimum Flash programming alignment in bytes (power of two in `1..32`) |
| `EKCFG_BOOT_XFER_BUF_SIZE` | `(128)` | Scratch buffer size in bytes for `ek_boot_run()` verification/copy (must be `>= EKCFG_BOOT_PROG_ALIGN` and a multiple of both `EKCFG_BOOT_PROG_ALIGN` and `4`) |
| `EKCFG_POSIX` | `0` | Enable POSIX compatibility layer (requires `EKCFG_OS=1` and `picolibc`; exposes `<pthread.h>` / `<semaphore.h>` from `include/posix` and activates `<sched.h>` / `<time.h>` POSIX declarations) |
| `EKCFG_POSIX_PTHREAD` | `1` | Enable POSIX threads & sync primitives (`pthread_*` / `sched_*` plus `pthread_setname_np`/`getname_np`/`tryjoin_np`/`timedjoin_np`) when `EKCFG_POSIX=1` |
| `EKCFG_POSIX_PTHREAD_DEFAULT_STACK` | `(2048U)` | Default stack size in bytes for `pthread_create()` |
| `EKCFG_POSIX_PTHREAD_KEYS_MAX` | `(16U)` | Maximum number of `pthread_key_t` TSD keys (`<= 64`) |
| `EKCFG_POSIX_SEM` | `1` | Enable unnamed POSIX semaphores (`<semaphore.h>`) when `EKCFG_POSIX=1` |
| `EKCFG_POSIX_CLOCK` | `1` | Enable POSIX clocks and sleep (`clock_*` / `nanosleep` / `sleep` / `usleep`) when `EKCFG_POSIX=1` |
| `EKCFG_POSIX_FS` | `EKCFG_VFS` | Enable POSIX file I/O & poll (`open`/`read`/`write`/`close`/`lseek`/`pread`/`pwrite`/`ioctl`/`fcntl`/`stat`/`fstat`/`access`/`isatty`/`mkdir`/`rmdir`/`poll`) backed by VFS when `EKCFG_POSIX=1` and `EKCFG_VFS=1` |
| `EKCFG_POSIX_MQUEUE` | `1` | Enable named priority-ordered POSIX message queues (`<mqueue.h>`) when `EKCFG_POSIX=1` |
| `EKCFG_POSIX_MQUEUE_MAX` | `(8U)` | Maximum concurrent named message queues (`1..32`) |
| `EKCFG_POSIX_MQUEUE_MAX_DESCS` | `(16U)` | Maximum open message queue descriptors (`1..64`) |
| `EKCFG_POSIX_MQUEUE_DEFAULT_MAXMSG` | `(8U)` | Default `mq_maxmsg` when `attr` is NULL in `mq_open` |
| `EKCFG_POSIX_MQUEUE_DEFAULT_MSGSIZE` | `(64U)` | Default `mq_msgsize` in bytes when `attr` is NULL in `mq_open` |
| `EKCFG_POSIX_TIMER` | `1` | Enable POSIX interval timers (`timer_create`/`settime`/`gettime`/`getoverrun`/`delete`, dispatching `SIGEV_THREAD` via a lazily-created `ek_os_workq`) |
| `EKCFG_POSIX_TIMERS_MAX` | `(16U)` | Maximum concurrent POSIX timers (`1..64`) |
| `EKCFG_POSIX_TIMER_WORKQ_STACK` | `(1024U)` | Stack size in bytes for the POSIX timer `SIGEV_THREAD` workq thread |

### 3. Board Memory Layout (`ek_board.h`)

| Macro | Description |
|---|---|
| `EKLD_FLASH_ORIGIN` / `EKLD_FLASH_LENGTH` | Single-image Flash start address and size (`EKCFG_BOOT=0`) |
| `EKLD_BOOT_ORIGIN` / `EKLD_BOOT_LENGTH` | Bootloader region start address and size (`EKCFG_BOOT=1`) |
| `EKLD_SLOT0_ORIGIN` / `EKLD_SLOT0_LENGTH` | Active application region `SLOT0` start address and size (`EKCFG_BOOT=1`) |
| `EKLD_SLOT1_ORIGIN` / `EKLD_SLOT1_LENGTH` | Staging/OTA region `SLOT1` start address/offset and size (`EKCFG_BOOT=1`) |
| `EKLD_SLOT1_EXTERNAL` | Set `1` if `SLOT1` resides on external non-XIP Flash (default `0`; skips internal overlap checks and omits `SLOT1` from linker `MEMORY`) |
| `EKLD_BOOT_HDR_SIZE` | Optional reserved application image header size in bytes (default `0`, must be 4-byte aligned and preserve vector alignment) |
| `EKLD_RAM_ORIGIN` / `EKLD_RAM_LENGTH` | Main RAM start address and size |
| `EKLD_TCMRAM_ORIGIN` / `EKLD_TCMRAM_LENGTH` | TCMRAM start address and size (set `LENGTH` to `0` if unused) |
| `EKLD_SDRAM0_ORIGIN` / `EKLD_SDRAM0_LENGTH` | External SDRAM0 start address and size (set to `0` if unused) |
| `EKLD_SDRAM1_ORIGIN` / `EKLD_SDRAM1_LENGTH` | External SDRAM1 start address and size (set to `0` if unused) |
| `EKLD_STACK_SIZE` / `EKLD_MIN_HEAP_SIZE` | Main stack size and minimum system heap size |

## Third-Party Dependencies

| Library | Purpose | License |
|---------|---------|---------|
| [TLSF](http://tlsf.baisoku.org) v3.1 | Real-time memory allocator (O(1) malloc/free) | BSD-style |
| [lwprintf](https://github.com/MaJerle/lwprintf) | Lightweight printf implementation | MIT |
| [picolibc](https://github.com/picolibc/picolibc) | Embedded C standard library | BSD |

## License

Original code in this project is licensed under MIT; see [LICENSE](LICENSE). Code under `third_party/` follows its respective licenses.
