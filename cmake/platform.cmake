# ============================================================================
# EK 平台配置入口（两阶段）
#
# project() 之前：
#   ek_platform_prepare(ARCH cm4 PICOLIBC ON [BUILD_TYPE Debug|Release])
#
# add_subdirectory(ek_platform) 之前：
#   ek_platform_configure(
#       CONF Core/Inc/ek_conf.h
#       BOARD Core/Inc/ek_board.h
#       SOC Core/Inc/ek_soc.h
#       SOC_TARGET gd32_soc)
# ============================================================================

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/arch.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/boot.cmake")

if(NOT DEFINED EK_LINKER_MODE)
    set(EK_LINKER_MODE auto CACHE STRING "EK linker mode (auto, off)")
endif()

function(ek_platform_prepare)
    cmake_parse_arguments(A "" "ARCH;PICOLIBC;TOOLCHAIN;BUILD_TYPE" "" ${ARGN})

    if(CMAKE_C_COMPILER_LOADED)
        message(FATAL_ERROR "ek_platform_prepare() must be called before project()")
    endif()
    if(NOT A_ARCH)
        message(FATAL_ERROR "ek_platform_prepare(ARCH <arch>) is required")
    endif()

    ek_arch_query("${A_ARCH}" _ek_arch)

    if(NOT DEFINED A_PICOLIBC)
        set(A_PICOLIBC OFF)
    endif()

    if(A_TOOLCHAIN)
        set(_tc "${A_TOOLCHAIN}")
    else()
        set(_tc "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/${_ek_arch_TOOLCHAIN}")
    endif()
    if(NOT EXISTS "${_tc}")
        message(FATAL_ERROR "ek_platform_prepare: toolchain file not found: ${_tc}")
    endif()

    set(PLATFORM "${A_ARCH}" CACHE STRING "EK target arch" FORCE)
    set(PICOLIBC "${A_PICOLIBC}" CACHE BOOL "Use picolibc" FORCE)
    set(PICOLIBC_PLATFORM "${_ek_arch_PICOLIBC_PLATFORM}" CACHE STRING
        "picolibc package platform" FORCE)
    set(CMAKE_TOOLCHAIN_FILE "${_tc}" CACHE FILEPATH "EK toolchain file" FORCE)
    set(EK_PLATFORM_ARCH "${A_ARCH}" CACHE INTERNAL "EK target arch")
    set(EK_LINKER_ARCH "${_ek_arch_LINKER_ARCH}" CACHE STRING "EK linker arch" FORCE)

    # 优先级：命令行 -DCMAKE_BUILD_TYPE > prepare(BUILD_TYPE ...) > 默认 Debug
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        if(A_BUILD_TYPE)
            set(_bt "${A_BUILD_TYPE}")
        else()
            set(_bt "Debug")
        endif()
        set(CMAKE_BUILD_TYPE "${_bt}" CACHE STRING
            "Build type (Debug, Release, RelWithDebInfo, MinSizeRel)" FORCE)
    endif()

    if(CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE MATCHES "^(Debug|Release|RelWithDebInfo|MinSizeRel)$")
        message(FATAL_ERROR "ek_platform_prepare: invalid CMAKE_BUILD_TYPE='${CMAKE_BUILD_TYPE}'")
    endif()
endfunction()

function(_ek_resolve_config_file out_var raw_path label expected_name fallback)
    if(raw_path)
        get_filename_component(_resolved "${raw_path}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT EXISTS "${_resolved}")
            message(FATAL_ERROR "${label}: file not found: ${_resolved}")
        endif()
        if(expected_name)
            get_filename_component(_fname "${_resolved}" NAME)
            if(NOT _fname STREQUAL "${expected_name}")
                message(FATAL_ERROR
                    "${label}: file must be named '${expected_name}', got '${_fname}'")
            endif()
        endif()
        set(${out_var} "${_resolved}" PARENT_SCOPE)
    else()
        set(${out_var} "${fallback}" PARENT_SCOPE)
    endif()
endfunction()

function(ek_platform_configure)
    cmake_parse_arguments(A ""
        "CONF;BOARD;LINKER;TEMPLATE;SOC;SOC_TARGET;BOOT_ROLE"
        ""
        ${ARGN})

    if(TARGET ek_platform)
        message(FATAL_ERROR "ek_platform_configure() must be called before add_subdirectory(ek_platform)")
    endif()
    if(NOT EK_PLATFORM_ARCH)
        message(FATAL_ERROR "ek_platform_configure: call ek_platform_prepare() before project()")
    endif()

    _ek_resolve_config_file(_conf "${A_CONF}" "ek_platform_configure(CONF)" "ek_conf.h" "")
    if(_conf)
        set(EK_CONF_PATH "${_conf}" CACHE STRING "Path to ek_conf.h" FORCE)
    endif()

    _ek_resolve_config_file(_board "${A_BOARD}" "ek_platform_configure(BOARD)" "ek_board.h" "")
    if(_board)
        set(EK_BOARD_PATH "${_board}" CACHE FILEPATH "Path to ek_board.h" FORCE)
    endif()

    _ek_resolve_config_file(_soc "${A_SOC}" "ek_platform_configure(SOC)" "ek_soc.h" "")
    if(_soc)
        set(EK_SOC_PATH "${_soc}" CACHE FILEPATH "Path to ek_soc.h" FORCE)
    endif()

    if(A_SOC_TARGET)
        set(EK_SOC_TARGET "${A_SOC_TARGET}" CACHE STRING "SoC target" FORCE)
    endif()

    _ek_resolve_config_file(_tpl "${A_TEMPLATE}" "ek_platform_configure(TEMPLATE)" "" "")
    if(_tpl)
        set(EK_LINKER_TEMPLATE "${_tpl}" CACHE FILEPATH "EK linker template" FORCE)
    endif()

    set(_mode "${A_LINKER}")
    if(NOT _mode)
        set(_mode auto)
    endif()
    if(NOT _mode MATCHES "^(auto|off)$")
        message(FATAL_ERROR "ek_platform_configure: LINKER must be auto or off (got ${_mode})")
    endif()
    set(EK_LINKER_MODE "${_mode}" CACHE STRING "EK linker mode (auto, off)" FORCE)

    if(DEFINED A_BOOT_ROLE AND NOT A_BOOT_ROLE STREQUAL "")
        if(NOT A_BOOT_ROLE MATCHES "^(0|1)$")
            message(FATAL_ERROR "ek_platform_configure: BOOT_ROLE must be 0 (BOOT) or 1 (APP), got '${A_BOOT_ROLE}'")
        endif()
        set(EK_BOOT_ROLE "${A_BOOT_ROLE}" CACHE STRING "EK boot image role (0=BOOT, 1=APP)" FORCE)
    else()
        set(EK_BOOT_ROLE "" CACHE STRING "EK boot image role (0=BOOT, 1=APP)" FORCE)
    endif()

    if(NOT EK_CONF_PATH)
        message(FATAL_ERROR "ek_platform_configure: CONF is required")
    endif()

    if(EK_PLATFORM_ARCH MATCHES "^cm" AND NOT EK_SOC_PATH)
        message(FATAL_ERROR
            "ek_platform_configure: SOC is required for Cortex-M targets (EK_PLATFORM_ARCH=${EK_PLATFORM_ARCH})")
    endif()

    if(EK_LINKER_MODE STREQUAL "auto" AND
       NOT EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$" AND
       NOT EK_BOARD_PATH)
        message(FATAL_ERROR
            "ek_platform_configure: BOARD is required for cross builds")
    endif()
endfunction()
