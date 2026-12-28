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

option(COHAVORA_OHOS_PACK_RELR
    "Enable DT_RELR dynamic relocation packing on OHOS (verified supported by HarmonyOS NEXT SDK 6.0.0 sysroot .relr.dyn)"
    ON)

option(COHAVORA_OHOS_PRIVATE_MIMALLOC
    "Isolate libcohavora_ohos_napi allocations onto private mimalloc with static C++ STL to avoid musl mallocng fragmentation"
    ${COHAVORA_ENABLE_MIMALLOC})
set(COHAVORA_OHOS_MIMALLOC_SOURCE_DIR "" CACHE PATH
    "Optional path to mimalloc source tree containing src/static.c for OHOS private allocator")

set(_cohavora_ohos_mimalloc_src "")
set(_cohavora_ohos_mimalloc_allowed FALSE)
if(COHAVORA_OHOS_PRIVATE_MIMALLOC)
    if(DEFINED OHOS_STL AND OHOS_STL STREQUAL "c++_static")
        set(_cohavora_ohos_mimalloc_allowed TRUE)
    else()
        message(STATUS
            "[OHOS] Skipping COHAVORA_OHOS_PRIVATE_MIMALLOC because OHOS_STL='${OHOS_STL}' is not 'c++_static' (avoids cross-DSO allocator mixing)")
    endif()
endif()
if(_cohavora_ohos_mimalloc_allowed)
    set(_cohavora_ohos_mimalloc_candidates)
    if(COHAVORA_OHOS_MIMALLOC_SOURCE_DIR)
        list(APPEND _cohavora_ohos_mimalloc_candidates "${COHAVORA_OHOS_MIMALLOC_SOURCE_DIR}")
    endif()
    list(APPEND _cohavora_ohos_mimalloc_candidates "${PROJECT_SOURCE_DIR}/deps/mimalloc")
    foreach(_cohavora_vcpkg_root IN ITEMS "${Z_VCPKG_ROOT_DIR}" "$ENV{VCPKG_ROOT}")
        if(_cohavora_vcpkg_root AND EXISTS "${_cohavora_vcpkg_root}/buildtrees/mimalloc/src")
            file(GLOB _cohavora_mimalloc_globs LIST_DIRECTORIES true
                "${_cohavora_vcpkg_root}/buildtrees/mimalloc/src/*")
            list(SORT _cohavora_mimalloc_globs)
            list(REVERSE _cohavora_mimalloc_globs)
            list(APPEND _cohavora_ohos_mimalloc_candidates ${_cohavora_mimalloc_globs})
        endif()
    endforeach()
    foreach(_cohavora_candidate IN LISTS _cohavora_ohos_mimalloc_candidates)
        if(EXISTS "${_cohavora_candidate}/src/static.c" AND
           EXISTS "${_cohavora_candidate}/include/mimalloc.h")
            set(_cohavora_ohos_mimalloc_src "${_cohavora_candidate}")
            break()
        endif()
    endforeach()
    unset(_cohavora_ohos_mimalloc_candidates)
    unset(_cohavora_mimalloc_globs)
    unset(_cohavora_candidate)
    unset(_cohavora_vcpkg_root)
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

set(_cohavora_ohos_version_script "${PROJECT_SOURCE_DIR}/cmake/exports/cohavora_ohos_napi.map")
target_link_options(cohavora_ohos_napi PRIVATE
    "-Wl,--wrap=clock_gettime"
    "-Wl,--exclude-libs,ALL"
    "-Wl,--version-script=${_cohavora_ohos_version_script}"
)
if(_cohavora_ohos_mimalloc_allowed AND _cohavora_ohos_mimalloc_src)
    add_library(cohavora_ohos_mimalloc STATIC "${_cohavora_ohos_mimalloc_src}/src/static.c")
    target_include_directories(cohavora_ohos_mimalloc PUBLIC
        "${_cohavora_ohos_mimalloc_src}/include")
    target_compile_definitions(cohavora_ohos_mimalloc PRIVATE
        MI_LIBC_MUSL=1
        MI_DEFAULT_ALLOW_THP=0
        "$<$<NOT:$<CONFIG:Debug>>:MI_DEBUG=0>")
    target_compile_options(cohavora_ohos_mimalloc PRIVATE
        -fvisibility=hidden
        -fno-emulated-tls
        -ftls-model=local-dynamic
        -Wno-unknown-pragmas
        -Wno-static-in-inline
        -Wno-unused-function
        -Wno-deprecated-declarations)
    set_target_properties(cohavora_ohos_mimalloc PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
        AUTOMOC OFF
        FOLDER "kernel")
    target_link_libraries(cohavora_ohos_napi PRIVATE cohavora_ohos_mimalloc)
    target_compile_definitions(cohavora_ohos_napi PRIVATE COHAVORA_OHOS_HAS_PRIVATE_MIMALLOC=1)
    target_link_options(cohavora_ohos_napi PRIVATE
        "-static-libstdc++"
        "-Wl,--wrap=malloc"
        "-Wl,--wrap=calloc"
        "-Wl,--wrap=realloc"
        "-Wl,--wrap=free"
        "-Wl,--wrap=posix_memalign"
        "-Wl,--wrap=strdup")
    message(STATUS "[OHOS] Private mimalloc enabled for cohavora_ohos_napi from ${_cohavora_ohos_mimalloc_src}")
elseif(_cohavora_ohos_mimalloc_allowed)
    message(STATUS "[OHOS] Private mimalloc source not found; falling back to system musl allocator")
endif()
unset(_cohavora_ohos_mimalloc_allowed)
unset(_cohavora_ohos_mimalloc_src)
if(COHAVORA_OHOS_PACK_RELR)
    target_link_options(cohavora_ohos_napi PRIVATE
        "$<$<CONFIG:Release>:-Wl,--pack-dyn-relocs=relr>")
endif()
set_property(TARGET cohavora_ohos_napi APPEND PROPERTY LINK_DEPENDS "${_cohavora_ohos_version_script}")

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
cohavora_optimize_sources_for_size(cohavora_ohos_napi
    src/kernel_ohos_napi/visual_effects_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/automation_ws_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/business_c_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/cohavora_ohos_napi_entry.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/danmaku_poll_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/kernel_c_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/media_plugin_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/offline_asr_napi.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_ohos_napi/protocol_bridge_napi.cpp)
