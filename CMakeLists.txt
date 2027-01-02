cmake_minimum_required(VERSION 3.20)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/platform.cmake")

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    if(NOT PLATFORM)
        message(FATAL_ERROR "PLATFORM is required (cm0..cm55, rv32imac, rv32imafc, rv64imac, rv64gc, host)")
    endif()
    ek_platform_prepare(ARCH "${PLATFORM}" PICOLIBC "${PICOLIBC}")
endif()

project(ek_platform C)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/linker.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/picolibc.cmake")

set(EK_CORES_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/assert.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/err.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/export.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/io.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/log.c
)

set(EK_MEM_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mem/heap.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mem/slab.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mem/arena.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mem/static_alloc.c
)

set(EK_CONTAINER_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/str.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/shared_ptr.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/str_view.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/ringbuf.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/snapshot.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/stack.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/bitstream.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/container/streambuf.c
)

set(EK_SCHED_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/sched/evoke.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/sched/picothread.c
)

set(EK_DEV_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dev/dev.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dev/spi_bus.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dev/i2c_bus.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/dev/serial.c
)

set(EK_VFS_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/vfs/vfs_priv.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/vfs/vfs_core.c
)

set(EK_SHELL_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/shell/shell.c
)

set(EK_OS_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/kernel/timeout.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/kernel/sched.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/kernel/waitq.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/kernel/kernel.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/core/thread.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/core/timer.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/core/tls.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/event.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/mutex.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/condvar.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/sem.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/rwlock.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/sync/barrier.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/ipc/fifo.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/ipc/msgq.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/os/ipc/workq.c
)

set(EK_BOOT_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/boot/boot.c
)

set(EK_POSIX_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_clock.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_sched.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_pthread.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_mutex.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_cond.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_rwlock.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_barrier.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_key.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_sem.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_fs.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_mqueue.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/posix_timer.c
)

set(PORT_SRCS)
if(PICOLIBC)
    list(APPEND PORT_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/port/clib/picolibc/picolibc_port.c
    )
else()
    list(APPEND PORT_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/port/clib/newlib/newlib_port.c
    )
endif()

if(EK_PLATFORM_ARCH MATCHES "^cm")
    enable_language(ASM)
    list(APPEND PORT_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/port/startup/cortexm/startup.S
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/arch.c
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/arch_boot.c
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/arch_coredump.c
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/arch_rtos.c
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/context.S
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/cortexm/fault.S
    )
elseif(EK_PLATFORM_ARCH MATCHES "^rv")
    list(APPEND PORT_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/riscv/arch.c
    )
elseif(EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$")
    list(APPEND PORT_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/host/arch.c
    )
else()
    message(FATAL_ERROR "ek_platform: unsupported EK_PLATFORM_ARCH=${EK_PLATFORM_ARCH}")
endif()

list(APPEND PORT_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/port/arch/stub/arch_stub.c
)

set(TP_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tlsf/tlsf.c
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lwprintf/lwprintf.c
)

set(EK_SRCS
    ${EK_CORES_SRCS}
    ${EK_MEM_SRCS}
    ${EK_CONTAINER_SRCS}
    ${EK_DEV_SRCS}
    ${EK_SCHED_SRCS}
    ${EK_VFS_SRCS}
    ${EK_SHELL_SRCS}
    ${EK_OS_SRCS}
    ${EK_BOOT_SRCS}
    ${EK_POSIX_SRCS}
)

set(EK_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tlsf
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lwprintf/inc
)

file(GLOB_RECURSE _ek_all_src CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
foreach(_src IN LISTS _ek_all_src)
    list(FIND EK_SRCS "${_src}" _idx)
    if(_idx EQUAL -1)
        message(FATAL_ERROR "ek_platform: source not listed in EK_*_SRCS: ${_src}")
    endif()
endforeach()

set(_EK_PLATFORM_ALL_SRCS ${EK_SRCS} ${PORT_SRCS} ${TP_SRCS} CACHE INTERNAL "ek_platform sources")
set(_EK_PLATFORM_INCLUDE_DIRS ${EK_INCLUDE_DIRS} CACHE INTERNAL "ek_platform include dirs")

function(_ek_platform_create_lib target)
    cmake_parse_arguments(A "" "CONF;BOARD;SOC;SOC_TARGET;LINKER_MODE;TEMPLATE;LD_OUTPUT;BOOT_ROLE" "DEFINES" ${ARGN})

    add_library(${target} OBJECT ${_EK_PLATFORM_ALL_SRCS})
    target_include_directories(${target} PUBLIC ${_EK_PLATFORM_INCLUDE_DIRS})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/os")

    if(A_CONF)
        get_filename_component(_conf_dir "${A_CONF}" DIRECTORY)
        target_include_directories(${target} BEFORE PUBLIC ${_conf_dir})
        target_compile_definitions(${target} PUBLIC EK_CONF_PATH="${A_CONF}")
    endif()

    if(A_BOARD)
        get_filename_component(_board_dir "${A_BOARD}" DIRECTORY)
        target_include_directories(${target} PUBLIC ${_board_dir})
        target_compile_definitions(${target} PUBLIC EK_BOARD_PATH="${A_BOARD}")
    endif()

    if(A_SOC)
        get_filename_component(_soc_dir "${A_SOC}" DIRECTORY)
        target_include_directories(${target} PRIVATE ${_soc_dir})
        target_compile_definitions(${target} PRIVATE EK_SOC_PATH="${A_SOC}")
    endif()

    if(A_SOC_TARGET)
        if(NOT TARGET ${A_SOC_TARGET})
            message(FATAL_ERROR
                "ek_platform: SOC_TARGET is not a defined target: ${A_SOC_TARGET}")
        endif()
        get_target_property(_soc_type ${A_SOC_TARGET} TYPE)
        if(NOT EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$" AND _soc_type STREQUAL "STATIC_LIBRARY")
            # 静态 SoC 库需以 whole-archive 参与链接（PUBLIC 唯一声明，避免 PRIVATE 先出现被 CMake 去重），才能让强定义 SystemInit/向量覆盖 startup.S 的弱实现
            target_link_libraries(${target} PUBLIC
                "-Wl,--whole-archive" ${A_SOC_TARGET} "-Wl,--no-whole-archive")
        else()
            target_link_libraries(${target} PUBLIC ${A_SOC_TARGET})
        endif()
    endif()

    target_compile_options(${target} PRIVATE
        -fdiagnostics-color=always
        -fdata-sections
        -ffunction-sections
    )

    set(_ld_defs ${A_DEFINES})

    if(PICOLIBC)
        target_compile_definitions(${target} PUBLIC EK_PLATFORM_PICOLIBC=1)
        list(APPEND _ld_defs "EK_PLATFORM_PICOLIBC=1")
    else()
        target_compile_definitions(${target} PUBLIC EK_PLATFORM_PICOLIBC=0)
        list(APPEND _ld_defs "EK_PLATFORM_PICOLIBC=0")
    endif()

    target_compile_definitions(${target} PUBLIC
        $<$<CONFIG:Debug>:EK_PLATFORM_DEBUG=1>
        $<$<NOT:$<CONFIG:Debug>>:EK_PLATFORM_DEBUG=0>
    )
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        list(APPEND _ld_defs "EK_PLATFORM_DEBUG=1")
    elseif(CMAKE_BUILD_TYPE)
        list(APPEND _ld_defs "EK_PLATFORM_DEBUG=0")
    endif()

    if(DEFINED A_BOOT_ROLE AND NOT A_BOOT_ROLE STREQUAL "")
        target_compile_definitions(${target} PUBLIC EK_PLATFORM_BOOT_ROLE=${A_BOOT_ROLE})
        list(APPEND _ld_defs "EK_PLATFORM_BOOT_ROLE=${A_BOOT_ROLE}")
    endif()

    if(A_DEFINES)
        target_compile_definitions(${target} PUBLIC ${A_DEFINES})
    endif()

    if(NOT A_LINKER_MODE STREQUAL "off")
        ek_linker_attach(${target}
            CONF "${A_CONF}"
            BOARD "${A_BOARD}"
            TEMPLATE "${A_TEMPLATE}"
            OUTPUT "${A_LD_OUTPUT}"
            DEFINES ${_ld_defs}
        )
    endif()

    if(PICOLIBC)
        ek_picolibc_apply(${target})
    endif()

    set(_ek_posix_enabled FALSE)
    if(PICOLIBC AND NOT EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$")
        if(A_CONF AND EXISTS "${A_CONF}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${A_CONF}")
            file(STRINGS "${A_CONF}" _ek_posix_match
                REGEX "^[ \t]*#[ \t]*define[ \t]+EKCFG_POSIX[ \t]+\\(?1U?\\)?([ \t]|$|/\\*|//)")
            if(_ek_posix_match)
                set(_ek_posix_enabled TRUE)
            endif()
        endif()
        if(NOT _ek_posix_enabled AND A_DEFINES)
            foreach(_def IN LISTS A_DEFINES)
                if(_def MATCHES "^EKCFG_POSIX=1U?$")
                    set(_ek_posix_enabled TRUE)
                    break()
                endif()
            endforeach()
        endif()
    endif()
    if(_ek_posix_enabled)
        target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include/posix")
        target_compile_definitions(${target} PUBLIC
            _POSIX_THREADS=1
            _POSIX_PRIORITY_SCHEDULING=1
            _POSIX_MONOTONIC_CLOCK=200112L
            _POSIX_CLOCK_SELECTION=200112L
            _POSIX_TIMERS=1
            _POSIX_TIMEOUTS=1
            _POSIX_REALTIME_SIGNALS=1
            _POSIX_MESSAGE_PASSING=1
            _POSIX_SEMAPHORES=1
            _POSIX_BARRIERS=200112L
            _POSIX_READER_WRITER_LOCKS=200112L
            _POSIX_THREAD_ATTR_STACKSIZE=1
            _POSIX_THREAD_ATTR_STACKADDR=1
            _POSIX_THREAD_PRIORITY_SCHEDULING=1
            _POSIX_THREAD_PRIO_INHERIT=1
            _UNIX98_THREAD_MUTEX_ATTRIBUTES=1
        )
    endif()
endfunction()

_ek_platform_create_lib(ek_platform
    CONF "${EK_CONF_PATH}"
    BOARD "${EK_BOARD_PATH}"
    SOC "${EK_SOC_PATH}"
    SOC_TARGET "${EK_SOC_TARGET}"
    LINKER_MODE "${EK_LINKER_MODE}"
    TEMPLATE "${EK_LINKER_TEMPLATE}"
    BOOT_ROLE "${EK_BOOT_ROLE}"
)

function(ek_platform_add_bootloader)
    cmake_parse_arguments(A ""
        "NAME;CONF;BOARD;SOC;SOC_TARGET;TEMPLATE"
        "SOURCES;INCLUDE_DIRS;LINK_LIBRARIES;COMPILE_OPTIONS;DEFINES"
        ${ARGN})

    set(_name "${A_NAME}")
    if(NOT _name)
        set(_name "bootloader")
    endif()

    _ek_resolve_config_file(_conf "${A_CONF}" "ek_platform_add_bootloader(CONF)" "ek_conf.h" "${EK_CONF_PATH}")
    _ek_resolve_config_file(_board "${A_BOARD}" "ek_platform_add_bootloader(BOARD)" "ek_board.h" "${EK_BOARD_PATH}")
    _ek_resolve_config_file(_soc "${A_SOC}" "ek_platform_add_bootloader(SOC)" "ek_soc.h" "${EK_SOC_PATH}")
    _ek_resolve_config_file(_tpl "${A_TEMPLATE}" "ek_platform_add_bootloader(TEMPLATE)" "" "${EK_LINKER_TEMPLATE}")

    set(_soc_target "${A_SOC_TARGET}")
    if(NOT _soc_target)
        set(_soc_target "${EK_SOC_TARGET}")
    endif()

    set(_lib "${_name}_ek_platform")
    _ek_platform_create_lib(${_lib}
        CONF "${_conf}"
        BOARD "${_board}"
        SOC "${_soc}"
        SOC_TARGET "${_soc_target}"
        LINKER_MODE "${EK_LINKER_MODE}"
        TEMPLATE "${_tpl}"
        LD_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${_name}.ld"
        BOOT_ROLE 0
        DEFINES ${A_DEFINES}
    )

    add_executable(${_name})
    if(A_SOURCES)
        target_sources(${_name} PRIVATE ${A_SOURCES})
    endif()
    if(A_INCLUDE_DIRS)
        target_include_directories(${_name} PRIVATE ${A_INCLUDE_DIRS})
    endif()
    # 确保 Bootloader 专属 ek_conf.h 目录优先级高于 A_INCLUDE_DIRS（避免主工程 include/ek_conf.h 抢占）
    get_filename_component(_conf_dir "${_conf}" DIRECTORY)
    target_include_directories(${_name} BEFORE PRIVATE "${_conf_dir}")
    # Bootloader 分区通常受限，默认优先体积优化，同时保留 A_COMPILE_OPTIONS 覆盖能力
    if(NOT EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$")
        target_compile_options(${_lib} PRIVATE -Os)
        target_compile_options(${_name} PRIVATE -Os)
    endif()
    if(A_COMPILE_OPTIONS)
        target_compile_options(${_name} PRIVATE ${A_COMPILE_OPTIONS})
    endif()
    target_link_libraries(${_name} PRIVATE ${_lib})
    if(A_LINK_LIBRARIES)
        target_link_libraries(${_name} PRIVATE ${A_LINK_LIBRARIES})
    endif()
endfunction()
