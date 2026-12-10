# 工具链前缀。默认依赖 PATH；xpack 等安装可用绝对路径，末尾保留 '-'。
# 例：-DRISCV_TOOLCHAIN_PREFIX=/opt/xpack-riscv-none-elf-gcc-15.2.0-1/bin/riscv-none-elf-
set(RISCV_TOOLCHAIN_PREFIX "riscv-none-elf-" CACHE STRING
    "RISC-V toolchain prefix, including path and trailing '-'")

set(_EK_TC_PROCESSOR        "riscv")
set(_EK_TC_FAMILY           "riscv")
set(_EK_TC_PREFIX           "${RISCV_TOOLCHAIN_PREFIX}")
set(_EK_TC_EXTRA_LINK_FLAGS "")
set(_EK_TC_TRY_COMPILE_VARS "RISCV_TOOLCHAIN_PREFIX")

include("${CMAKE_CURRENT_LIST_DIR}/gcc-embedded-common.cmake")
