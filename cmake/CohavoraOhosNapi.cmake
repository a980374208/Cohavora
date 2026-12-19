# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

if(COHAVORA_IS_OHOS)
    set(cohavora_ohos_napi_default ON)
else()
    set(cohavora_ohos_napi_default OFF)
endif()

option(COHAVORA_BUILD_OHOS_NAPI
    "Build libcohavora_ohos_napi shared library for HarmonyOS NEXT"
    ${cohavora_ohos_napi_default})

if(NOT COHAVORA_BUILD_OHOS_NAPI)
    return()
endif()

if(NOT COHAVORA_IS_OHOS)
    message(FATAL_ERROR
        "COHAVORA_BUILD_OHOS_NAPI=ON requires COHAVORA_IS_OHOS (HarmonyOS NEXT toolchain).")
endif()

find_library(COHAVORA_OHOS_ACE_NAPI_LIB ace_napi.z REQUIRED)
find_library(COHAVORA_OHOS_ACE_NDK_LIB ace_ndk.z REQUIRED)
find_library(COHAVORA_OHOS_QOS_LIB qos REQUIRED)
find_library(COHAVORA_OHOS_Z_LIB z)

add_library(cohavora_ohos_napi SHARED
    src/kernel_ohos_napi/visual_effects_napi.cpp
    src/visual_effects/effect.cpp
    src/visual_effects/egl_host.cpp
    src/visual_effects/theme_package.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/automation_ws_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/business_c_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/cohavora_ohos_napi_entry.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/danmaku_poll_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/kernel_c_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/media_plugin_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/napi_common.h
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/offline_asr_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/protocol_bridge_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/xcomponent_render_napi.cpp
)

target_include_directories(cohavora_ohos_napi PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_SOURCE_DIR}"
)

target_link_libraries(cohavora_ohos_napi PRIVATE
    cohavora_kernel_c
    cohavora_kernel_rtc
    cohavora_business_c
    cohavora_webrtc_sdk
    nlohmann_json::nlohmann_json
    OpenSSL::Crypto
    "${COHAVORA_OHOS_ACE_NAPI_LIB}"
    "${COHAVORA_OHOS_ACE_NDK_LIB}"
    "${COHAVORA_OHOS_QOS_LIB}"
)

if(COHAVORA_OHOS_Z_LIB)
    target_link_libraries(cohavora_ohos_napi PRIVATE "${COHAVORA_OHOS_Z_LIB}")
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_ZLIB=1)
elseif(TARGET ZLIB::ZLIB)
    target_link_libraries(cohavora_ohos_napi PRIVATE ZLIB::ZLIB)
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_ZLIB=1)
else()
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_ZLIB=0)
endif()

if(TARGET WebP::webp)
    target_link_libraries(cohavora_ohos_napi PRIVATE WebP::webp)
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_WEBP=1)
elseif(TARGET WebP::webpdecoder)
    target_link_libraries(cohavora_ohos_napi PRIVATE WebP::webpdecoder)
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_WEBP=1)
else()
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_FX_HAS_WEBP=0)
endif()

target_compile_options(cohavora_ohos_napi PRIVATE
    -Werror=unguarded-availability
    -Werror=deprecated-declarations
)

target_link_options(cohavora_ohos_napi PRIVATE
    -Wl,--wrap=clock_gettime
)

if(COHAVORA_ENABLE_AUTOMATION_WS)
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_ENABLE_AUTOMATION_WS=1)
endif()

set_target_properties(cohavora_ohos_napi PROPERTIES
    AUTOMOC OFF
    OUTPUT_NAME cohavora_ohos_napi
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "kernel"
)
