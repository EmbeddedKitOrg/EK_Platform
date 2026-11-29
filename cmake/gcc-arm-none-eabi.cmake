set(_EK_TC_PROCESSOR "arm")
set(_EK_TC_FAMILY    "arm")
set(_EK_TC_PREFIX    "arm-none-eabi-")

# picolibc 时由 cmake/picolibc.cmake 注入 --specs，工具链不再叠加 nano.specs
if(NOT PICOLIBC)
    set(_EK_TC_EXTRA_LINK_FLAGS "--specs=nano.specs")
else()
    set(_EK_TC_EXTRA_LINK_FLAGS "")
endif()
set(_EK_TC_TRY_COMPILE_VARS "")

include("${CMAKE_CURRENT_LIST_DIR}/gcc-embedded-common.cmake")
