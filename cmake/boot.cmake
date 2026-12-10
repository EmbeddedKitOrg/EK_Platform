# ============================================================================
# EK Bootloader 固件打包集成
# ============================================================================

include_guard(GLOBAL)

function(ek_platform_pack_image)
    cmake_parse_arguments(A
        "OTA"
        "TARGET;PLATFORM_TARGET;LD_SCRIPT;VERSION;OUT_DIR;OUT_NAME;OTA_LAYOUT"
        ""
        ${ARGN})

    set(_target "${A_TARGET}")
    if(NOT _target AND A_UNPARSED_ARGUMENTS)
        list(GET A_UNPARSED_ARGUMENTS 0 _target)
    endif()
    if(NOT _target OR NOT TARGET "${_target}")
        message(FATAL_ERROR "ek_platform_pack_image: invalid TARGET '${_target}'")
    endif()

    if(EK_PLATFORM_ARCH MATCHES "^(host|x86_64)$")
        return()
    endif()

    set(_plat_target "${A_PLATFORM_TARGET}")
    if(NOT _plat_target)
        set(_plat_target "ek_platform")
    endif()

    set(_ld "${A_LD_SCRIPT}")
    if(NOT _ld AND TARGET "${_plat_target}")
        get_target_property(_ld "${_plat_target}" EK_LINKER_SCRIPT)
    endif()
    if(NOT _ld OR NOT EXISTS "${_ld}")
        message(STATUS "ek_platform_pack_image: linker script not found for '${_target}', skip")
        return()
    endif()

    file(READ "${_ld}" _ld_text)
    if(NOT (_ld_text MATCHES "PROVIDE\\(_ek_slot0_start" AND _ld_text MATCHES ">[ \t]*SLOT0"))
        message(STATUS "ek_platform_pack_image: '${_target}' is not linked into SLOT0, skip")
        return()
    endif()

    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    set(_mkimage "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/mkimage.py")
    get_filename_component(_mkimage "${_mkimage}" ABSOLUTE)
    if(NOT EXISTS "${_mkimage}")
        message(FATAL_ERROR "ek_platform_pack_image: script not found: ${_mkimage}")
    endif()

    if(NOT CMAKE_OBJCOPY)
        message(FATAL_ERROR "ek_platform_pack_image: CMAKE_OBJCOPY is not set")
    endif()

    set(_ver "${A_VERSION}")
    if(NOT _ver)
        set(_ver "1")
    endif()

    set(_out_dir "${A_OUT_DIR}")
    if(NOT _out_dir)
        get_target_property(_out_dir "${_target}" RUNTIME_OUTPUT_DIRECTORY)
        if(NOT _out_dir)
            get_target_property(_out_dir "${_target}" BINARY_DIR)
        endif()
    endif()

    set(_stem "${A_OUT_NAME}")
    if(NOT _stem)
        get_target_property(_stem "${_target}" OUTPUT_NAME)
        if(NOT _stem)
            set(_stem "${_target}")
        endif()
    endif()

    set(_out_bin "${_out_dir}/${_stem}.bin")
    set(_out_hex "${_out_dir}/${_stem}_signed.hex")
    set(_byproducts "${_out_bin}" "${_out_hex}")
    set(_mk_args
        --ld "${_ld}"
        --bin "${_out_bin}"
        --version "${_ver}"
        --out-hex "${_out_hex}")

    if(A_OTA)
        set(_out_ota "${_out_dir}/${_stem}_ota.bin")
        list(APPEND _byproducts "${_out_ota}")
        list(APPEND _mk_args --out-ota "${_out_ota}")
        if(A_OTA_LAYOUT)
            list(APPEND _mk_args --ota-layout "${A_OTA_LAYOUT}")
        endif()
    endif()

    set(_pack_cfg "${CMAKE_CURRENT_BINARY_DIR}/${_target}_pack.cfg")
    set(_pack_cfg_content
        "VERSION=${_ver}\nOTA=${A_OTA}\nOTA_LAYOUT=${A_OTA_LAYOUT}\nLD=${_ld}\nOUT_DIR=${_out_dir}\nOUT_NAME=${_stem}\n")
    set(_write_cfg TRUE)
    if(EXISTS "${_pack_cfg}")
        file(READ "${_pack_cfg}" _old_cfg)
        if(_old_cfg STREQUAL _pack_cfg_content)
            set(_write_cfg FALSE)
        endif()
    endif()
    if(_write_cfg)
        file(WRITE "${_pack_cfg}" "${_pack_cfg_content}")
    endif()

    add_custom_command(
        OUTPUT ${_byproducts}
        COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${_target}>" "${_out_bin}"
        COMMAND "${Python3_EXECUTABLE}" "${_mkimage}" ${_mk_args}
        DEPENDS ${_target} "${_ld}" "${_mkimage}" "${_pack_cfg}"
        COMMENT "Packing ${_target} image with CRC-32 metadata"
        VERBATIM)
    add_custom_target(${_target}_pack ALL DEPENDS ${_byproducts})
endfunction()
