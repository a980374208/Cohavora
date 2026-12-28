# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# The document is value-only; Qt rendering and interaction have a separate owner.
add_library(cohavora_whiteboard_model STATIC
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_asset.cpp
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_asset.h
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_document.cpp
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_document.h
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_runtime.cpp
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_runtime.h)
target_include_directories(cohavora_whiteboard_model PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_whiteboard_model PRIVATE
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    cohavora_fast_json)
if(WIN32)
    target_link_libraries(cohavora_whiteboard_model PRIVATE
        crypt32
        ws2_32)
endif()
set_target_properties(cohavora_whiteboard_model PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    FOLDER "whiteboard")
if(MSVC)
    target_compile_options(cohavora_whiteboard_model PRIVATE /utf-8)
endif()
cohavora_optimize_target_for_size(cohavora_whiteboard_model)
