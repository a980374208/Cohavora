# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

add_library(cohavora_business_c STATIC
    ${PROJECT_SOURCE_DIR}/src/business_c/cohavora_business_c.h
    ${PROJECT_SOURCE_DIR}/src/business_c/business_c_common.h
    ${PROJECT_SOURCE_DIR}/src/business_c/local_meeting_recorder_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/remote_control_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/chat_attachment_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/session_lifecycle_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/media_intent_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/orchestration_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/account_auth_retry_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/prejoin_minutes_update_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/offline_asr_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/collab_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/net_protocol_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/agent_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/screen_share_policy_c.cpp
    ${PROJECT_SOURCE_DIR}/src/business_c/events_fb_v4_c.cpp
)

find_package(flatbuffers CONFIG QUIET)
find_path(COHAVORA_FLATBUFFERS_INCLUDE_DIR
    NAMES flatbuffers/flatbuffers.h
    HINTS
        "${PROJECT_SOURCE_DIR}/deps/vcpkg_installed/x64-windows-static/include"
        "${PROJECT_SOURCE_DIR}/deps/vcpkg_installed/x64-windows/include"
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_include_directories(cohavora_business_c
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src/business_c"
    PRIVATE
        "${PROJECT_SOURCE_DIR}"
        $<$<BOOL:${COHAVORA_FLATBUFFERS_INCLUDE_DIR}>:${COHAVORA_FLATBUFFERS_INCLUDE_DIR}>
)

if(TARGET flatbuffers::flatbuffers)
    target_link_libraries(cohavora_business_c PRIVATE flatbuffers::flatbuffers)
endif()

target_link_libraries(cohavora_business_c
    PRIVATE
        cohavora_business_core
        OpenSSL::Crypto
        nlohmann_json::nlohmann_json
)

set_target_properties(cohavora_business_c PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "kernel"
)

if(MSVC)
    target_compile_options(cohavora_business_c PRIVATE /utf-8)
    target_compile_definitions(cohavora_business_c PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
