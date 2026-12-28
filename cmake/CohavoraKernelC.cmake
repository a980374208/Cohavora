# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

add_library(cohavora_kernel_c STATIC
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_kernel_c.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_kernel_c.h
    ${PROJECT_SOURCE_DIR}/src/kernel_c/kernel_c_internal.h
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_danmaku_poll_c.h
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_media_effect_c.h
    ${PROJECT_SOURCE_DIR}/src/kernel_c/danmaku_poll_c.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_c/media_plugin_c.cpp
)

target_include_directories(cohavora_kernel_c PUBLIC
    "${PROJECT_SOURCE_DIR}/src/kernel_c"
    "${PROJECT_SOURCE_DIR}/src"
)

target_include_directories(cohavora_kernel_c PRIVATE
    "${PROJECT_SOURCE_DIR}"
)

target_link_libraries(cohavora_kernel_c PRIVATE
    cohavora_kernel
    cohavora_business_c
)

if(COHAVORA_ENABLE_AUTOMATION_WS)
    target_link_libraries(cohavora_kernel_c PRIVATE
        cohavora_automation_ws
    )
    target_compile_definitions(cohavora_kernel_c PRIVATE
        COHAVORA_ENABLE_AUTOMATION_WS=1
    )
endif()

set_target_properties(cohavora_kernel_c PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    FOLDER "kernel"
)

if(MSVC)
    target_compile_options(cohavora_kernel_c PRIVATE /utf-8)
endif()
cohavora_optimize_target_for_size(cohavora_kernel_c)
