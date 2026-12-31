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
    ${PROJECT_SOURCE_DIR}/src/business_c/guild_policy_c.cpp
)

find_package(flatbuffers CONFIG QUIET)
unset(COHAVORA_FLATBUFFERS_INCLUDE_DIR CACHE)
unset(COHAVORA_FLATBUFFERS_INCLUDE_DIR)
set(_cohavora_flatbuffers_isolated_inc "")

if(NOT TARGET flatbuffers::flatbuffers)
    set(_cohavora_fb_candidate_roots "")
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        list(APPEND _cohavora_fb_candidate_roots
            "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
    endif()
    list(APPEND _cohavora_fb_candidate_roots
        "${PROJECT_SOURCE_DIR}/deps/vcpkg_installed/x64-windows-static/include"
        "${PROJECT_SOURCE_DIR}/deps/vcpkg_installed/x64-windows/include")

    set(_cohavora_fb_src_dir "")
    foreach(_fb_root IN LISTS _cohavora_fb_candidate_roots)
        if(EXISTS "${_fb_root}/flatbuffers/flatbuffers.h")
            set(_cohavora_fb_src_dir "${_fb_root}/flatbuffers")
            break()
        endif()
    endforeach()

    if(NOT _cohavora_fb_src_dir)
        message(FATAL_ERROR
            "cohavora_business_c requires flatbuffers/flatbuffers.h (checked target vcpkg triplet and deps/vcpkg_installed).")
    endif()

    set(_cohavora_flatbuffers_isolated_inc
        "${CMAKE_CURRENT_BINARY_DIR}/cohavora_flatbuffers_headers")
    file(MAKE_DIRECTORY "${_cohavora_flatbuffers_isolated_inc}")
    file(COPY "${_cohavora_fb_src_dir}"
         DESTINATION "${_cohavora_flatbuffers_isolated_inc}")
endif()

target_include_directories(cohavora_business_c
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src/business_c"
    PRIVATE
        "${PROJECT_SOURCE_DIR}"
)

if(_cohavora_flatbuffers_isolated_inc)
    set_source_files_properties(
        "${PROJECT_SOURCE_DIR}/src/business_c/events_fb_v4_c.cpp"
        PROPERTIES INCLUDE_DIRECTORIES "${_cohavora_flatbuffers_isolated_inc}"
    )
endif()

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
cohavora_optimize_target_for_size(cohavora_business_c)
