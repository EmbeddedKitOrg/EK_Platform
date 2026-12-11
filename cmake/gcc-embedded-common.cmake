# ============================================================================
# EK 嵌入式 GCC 工具链公共配置
#
# 由 gcc-arm-none-eabi.cmake / gcc-riscv-none-elf.cmake 引入；
# 调用前需设置：_EK_TC_PROCESSOR / _EK_TC_FAMILY / _EK_TC_PREFIX，
# 可选设置：_EK_TC_EXTRA_LINK_FLAGS / _EK_TC_TRY_COMPILE_VARS。
# ============================================================================

set(CMAKE_SYSTEM_NAME             Generic)
set(CMAKE_SYSTEM_PROCESSOR        "${_EK_TC_PROCESSOR}")
set(CMAKE_C_COMPILER_ID           GNU)
set(CMAKE_CXX_COMPILER_ID         GNU)

set(CMAKE_C_COMPILER              "${_EK_TC_PREFIX}gcc")
set(CMAKE_ASM_COMPILER            "${CMAKE_C_COMPILER}")
set(CMAKE_CXX_COMPILER            "${_EK_TC_PREFIX}g++")
set(CMAKE_OBJCOPY                 "${_EK_TC_PREFIX}objcopy")
set(CMAKE_SIZE                    "${_EK_TC_PREFIX}size")

set(CMAKE_EXECUTABLE_SUFFIX_ASM   ".elf")
set(CMAKE_EXECUTABLE_SUFFIX_C     ".elf")
set(CMAKE_EXECUTABLE_SUFFIX_CXX   ".elf")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

include("${CMAKE_CURRENT_LIST_DIR}/arch.cmake")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PLATFORM ${_EK_TC_TRY_COMPILE_VARS})

if(NOT PLATFORM)
    message(FATAL_ERROR "PLATFORM is required; call ek_platform_prepare(ARCH ...) before project()")
endif()

ek_arch_query("${PLATFORM}" _ek_arch)
if(NOT _ek_arch_FAMILY STREQUAL "${_EK_TC_FAMILY}")
    message(FATAL_ERROR "${CMAKE_CURRENT_LIST_FILE}: PLATFORM=${PLATFORM} is not a ${_EK_TC_FAMILY} target")
endif()

set(CMAKE_C_FLAGS_INIT   "${_ek_arch_FLAGS} -Wall -fdata-sections -ffunction-sections")
set(CMAKE_ASM_FLAGS_INIT "${_ek_arch_FLAGS} -x assembler-with-cpp -MMD -MP")
set(CMAKE_CXX_FLAGS_INIT "${_ek_arch_FLAGS} -Wall -fdata-sections -ffunction-sections -fno-rtti -fno-exceptions -fno-threadsafe-statics")

set(CMAKE_C_FLAGS_DEBUG            "-O0 -g3"          CACHE STRING "")
set(CMAKE_C_FLAGS_RELEASE          "-Os -g0 -DNDEBUG" CACHE STRING "")
set(CMAKE_C_FLAGS_RELWITHDEBINFO   "-O2 -g3 -DNDEBUG" CACHE STRING "")
set(CMAKE_C_FLAGS_MINSIZEREL       "-Os -g0 -DNDEBUG" CACHE STRING "")
set(CMAKE_CXX_FLAGS_DEBUG          "-O0 -g3"          CACHE STRING "")
set(CMAKE_CXX_FLAGS_RELEASE        "-Os -g0 -DNDEBUG" CACHE STRING "")
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g3 -DNDEBUG" CACHE STRING "")
set(CMAKE_CXX_FLAGS_MINSIZEREL     "-Os -g0 -DNDEBUG" CACHE STRING "")

set(_ek_ld_init "${_ek_arch_FLAGS}")
if(_EK_TC_EXTRA_LINK_FLAGS)
    set(_ek_ld_init "${_ek_ld_init} ${_EK_TC_EXTRA_LINK_FLAGS}")
endif()
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_ek_ld_init} -Wl,--gc-sections -Wl,--print-memory-usage")
