# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

if(ANDROID)
    set(cohavora_jni_default ON)
else()
    set(cohavora_jni_default OFF)
endif()

option(COHAVORA_BUILD_JNI
    "Build libcohavora_kernel_jni shared library"
    ${cohavora_jni_default})

if(NOT COHAVORA_BUILD_JNI)
    return()
endif()

add_library(cohavora_kernel_jni SHARED
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/account_scope_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/auth_request_policy_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/automation_ws_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/chat_attachment_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/cohavora_kernel_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/danmaku_poll_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/kernel_v1_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/local_meeting_recorder_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/media_intent_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/media_plugin_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/offline_asr_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/orchestration_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/protocol_bridge_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/remote_control_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/session_lifecycle_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/update_manifest_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/user_event_retry_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/visual_effects_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/visual_effects/effect.cpp
    ${PROJECT_SOURCE_DIR}/src/visual_effects/theme_package.cpp
)

target_include_directories(cohavora_kernel_jni PRIVATE
    "${PROJECT_SOURCE_DIR}/src/kernel_jni"
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_SOURCE_DIR}"
)
if(ANDROID)
    target_sources(cohavora_kernel_jni PRIVATE
        ${PROJECT_SOURCE_DIR}/src/kernel_jni/camera2_capturer_jni.cpp
        ${PROJECT_SOURCE_DIR}/src/kernel_jni/surface_renderer_jni.cpp
        ${PROJECT_SOURCE_DIR}/src/visual_effects/egl_host.cpp)
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/kernel_jni/camera2_capturer_jni.cpp
        PROPERTIES COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__)
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/kernel_jni/surface_renderer_jni.cpp
        PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti")
    find_library(COHAVORA_ANDROID_Z_LIB z REQUIRED)
    target_link_libraries(cohavora_kernel_jni PRIVATE
        "${COHAVORA_ANDROID_LIB}"
        "${COHAVORA_ANDROID_EGL_LIB}"
        "${COHAVORA_ANDROID_GLES_LIB}"
        "${COHAVORA_ANDROID_Z_LIB}")
    target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_ZLIB=1)
else()
    if(TARGET ZLIB::ZLIB)
        target_link_libraries(cohavora_kernel_jni PRIVATE ZLIB::ZLIB)
        target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_ZLIB=1)
    else()
        target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_ZLIB=0)
    endif()
endif()
if(TARGET WebP::webp)
    target_link_libraries(cohavora_kernel_jni PRIVATE WebP::webp)
    target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_WEBP=1)
elseif(TARGET WebP::webpdecoder)
    target_link_libraries(cohavora_kernel_jni PRIVATE WebP::webpdecoder)
    target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_WEBP=1)
else()
    target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_FX_HAS_WEBP=0)
endif()

target_link_libraries(cohavora_kernel_jni PRIVATE
    cohavora_kernel_c
    cohavora_business_c
    nlohmann_json::nlohmann_json
)

if(COHAVORA_ENABLE_AUTOMATION_WS)
    target_compile_definitions(cohavora_kernel_jni PRIVATE COHAVORA_ENABLE_AUTOMATION_WS=1)
endif()

set_target_properties(cohavora_kernel_jni PROPERTIES
    AUTOMOC OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "kernel"
)
cohavora_optimize_sources_for_size(cohavora_kernel_jni
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/account_scope_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/auth_request_policy_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/automation_ws_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/chat_attachment_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/cohavora_kernel_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/danmaku_poll_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/kernel_v1_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/local_meeting_recorder_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/media_intent_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/media_plugin_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/offline_asr_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/orchestration_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/protocol_bridge_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/remote_control_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/session_lifecycle_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/update_manifest_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/user_event_retry_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/visual_effects_jni.cpp)

if(ANDROID)
    find_library(COHAVORA_ANDROID_LOG_LIB log REQUIRED)
    set(_cohavora_jni_version_script "${PROJECT_SOURCE_DIR}/cmake/exports/cohavora_kernel_jni.map")
    target_link_libraries(cohavora_kernel_jni PRIVATE "${COHAVORA_ANDROID_LOG_LIB}")
    target_link_options(cohavora_kernel_jni PRIVATE
        "-Wl,-z,max-page-size=16384"
        "-Wl,--exclude-libs,ALL"
        "-Wl,--version-script=${_cohavora_jni_version_script}"
        "$<$<CONFIG:Release>:-Wl,--pack-dyn-relocs=android>")
    set_property(TARGET cohavora_kernel_jni APPEND PROPERTY LINK_DEPENDS "${_cohavora_jni_version_script}")
elseif(WIN32)
    target_compile_options(cohavora_kernel_jni PRIVATE /utf-8)
    target_compile_definitions(cohavora_kernel_jni PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(cohavora_kernel_jni PRIVATE
        "-Wl,--no-undefined"
        "-Wl,-z,relro,-z,now"
        "-Wl,-z,noexecstack")
endif()

if(NOT ANDROID)
    find_package(JNI REQUIRED)
    target_include_directories(cohavora_kernel_jni PRIVATE ${JNI_INCLUDE_DIRS})
endif()
