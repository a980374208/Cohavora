# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

# Select MSVC debug information before enabling C/C++ so CMake does not inject
# legacy flags into every configuration. Debug keeps cache-friendly embedded
# symbols, RelWithDebInfo emits a PDB, and release configurations stay lean.
if(NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
        "$<$<CONFIG:Debug>:Embedded>$<$<CONFIG:RelWithDebInfo>:ProgramDatabase>")
endif()

# Locate the relocated manifest before the vcpkg toolchain is loaded. Migrate
# the old project-root cache value while preserving custom manifest directories.
if(NOT DEFINED VCPKG_MANIFEST_DIR OR VCPKG_MANIFEST_DIR STREQUAL ""
        OR VCPKG_MANIFEST_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(VCPKG_MANIFEST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/vcpkg"
        CACHE PATH "Directory containing the vcpkg manifest" FORCE)
endif()

option(COHAVORA_BUILD_KERNEL_ONLY
    "Build only the cross-platform pure-C++ kernel targets without Qt or desktop capture/media/UI"
    OFF)

if(NOT DEFINED VCPKG_MANIFEST_FEATURES)
    if(COHAVORA_BUILD_KERNEL_ONLY
            OR (DEFINED COHAVORA_BUILD_MEETING_APP AND NOT COHAVORA_BUILD_MEETING_APP)
            OR (DEFINED CMAKE_SYSTEM_NAME AND CMAKE_SYSTEM_NAME STREQUAL "OHOS"))
        set(VCPKG_MANIFEST_FEATURES "")
    else()
        set(VCPKG_MANIFEST_FEATURES "desktop-ui")
    endif()
endif()

set(cohavora_preproject_crosscompiling OFF)
if((DEFINED CMAKE_SYSTEM_NAME AND NOT CMAKE_SYSTEM_NAME STREQUAL ""
            AND NOT CMAKE_SYSTEM_NAME STREQUAL CMAKE_HOST_SYSTEM_NAME)
        OR (DEFINED ANDROID_ABI AND NOT ANDROID_ABI STREQUAL "")
        OR (DEFINED VCPKG_CHAINLOAD_TOOLCHAIN_FILE
            AND NOT VCPKG_CHAINLOAD_TOOLCHAIN_FILE STREQUAL ""))
    set(cohavora_preproject_crosscompiling ON)
endif()

# A vcpkg manifest is activated only when its toolchain is loaded before the
# first project() call. Keep explicit toolchains authoritative, and make the
# documented bare configure command work when VCPKG_ROOT is available.
if(NOT cohavora_preproject_crosscompiling AND CMAKE_HOST_WIN32)
    set(COHAVORA_DEPENDENCY_ARCHITECTURE "x64" CACHE STRING
        "Architecture of the bundled WebRTC and Qt dependency set")
    set_property(CACHE COHAVORA_DEPENDENCY_ARCHITECTURE PROPERTY STRINGS x64)

    set(cohavora_requested_architecture "${CMAKE_GENERATOR_PLATFORM}")
    if(cohavora_requested_architecture STREQUAL ""
            AND DEFINED ENV{VSCMD_ARG_TGT_ARCH})
        set(cohavora_requested_architecture "$ENV{VSCMD_ARG_TGT_ARCH}")
    endif()
    if(cohavora_requested_architecture STREQUAL "")
        set(cohavora_requested_architecture "x64")
    endif()
    string(TOLOWER "${cohavora_requested_architecture}"
        cohavora_requested_architecture)
    if(cohavora_requested_architecture MATCHES "^(amd64|x86_64)$")
        set(cohavora_requested_architecture "x64")
    endif()
    if(NOT cohavora_requested_architecture STREQUAL
            COHAVORA_DEPENDENCY_ARCHITECTURE)
        message(FATAL_ERROR
            "The bundled WebRTC and Qt dependencies support x64 only; "
            "requested generator/toolchain architecture is "
            "'${cohavora_requested_architecture}'.")
    endif()

    if(NOT DEFINED VCPKG_TARGET_TRIPLET OR VCPKG_TARGET_TRIPLET STREQUAL "")
        set(VCPKG_TARGET_TRIPLET "x64-windows-static"
            CACHE STRING "vcpkg target triplet")
    elseif(NOT VCPKG_TARGET_TRIPLET MATCHES "^x64-")
        message(FATAL_ERROR
            "VCPKG_TARGET_TRIPLET='${VCPKG_TARGET_TRIPLET}' does not match "
            "the x64 WebRTC and Qt dependency set.")
    endif()
    unset(cohavora_requested_architecture)
elseif(NOT cohavora_preproject_crosscompiling AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    if(NOT DEFINED VCPKG_TARGET_TRIPLET OR VCPKG_TARGET_TRIPLET STREQUAL "")
        set(VCPKG_TARGET_TRIPLET "x64-linux"
            CACHE STRING "vcpkg target triplet")
    elseif(NOT VCPKG_TARGET_TRIPLET MATCHES "^x64-linux($|-)")
        message(FATAL_ERROR
            "VCPKG_TARGET_TRIPLET='${VCPKG_TARGET_TRIPLET}' must target x64 Linux.")
    endif()
    if(DEFINED DEPS_DIR AND NOT DEPS_DIR STREQUAL "")
        get_filename_component(cohavora_linux_deps_dir "${DEPS_DIR}"
            ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    else()
        set(cohavora_linux_deps_dir "${CMAKE_CURRENT_SOURCE_DIR}/deps")
    endif()
    if(NOT DEFINED VCPKG_INSTALLED_DIR OR VCPKG_INSTALLED_DIR STREQUAL "")
        set(VCPKG_INSTALLED_DIR "${cohavora_linux_deps_dir}/vcpkg_installed"
            CACHE PATH "Linux vcpkg installed dependencies" FORCE)
    endif()
    if(NOT DEFINED ENV{VCPKG_DOWNLOADS} OR "$ENV{VCPKG_DOWNLOADS}" STREQUAL "")
        set(ENV{VCPKG_DOWNLOADS} "${cohavora_linux_deps_dir}/vcpkg_downloads")
    endif()
    unset(cohavora_linux_deps_dir)
endif()

if((NOT DEFINED CMAKE_TOOLCHAIN_FILE OR CMAKE_TOOLCHAIN_FILE STREQUAL "")
        AND DEFINED ENV{VCPKG_ROOT})
    file(TO_CMAKE_PATH "$ENV{VCPKG_ROOT}" cohavora_vcpkg_root)
    set(cohavora_vcpkg_toolchain
        "${cohavora_vcpkg_root}/scripts/buildsystems/vcpkg.cmake")
    if(EXISTS "${cohavora_vcpkg_toolchain}")
        set(CMAKE_TOOLCHAIN_FILE "${cohavora_vcpkg_toolchain}"
            CACHE FILEPATH "CMake toolchain file" FORCE)
    endif()
    unset(cohavora_vcpkg_toolchain)
    unset(cohavora_vcpkg_root)
endif()

project(Cohavora VERSION 1.1.0
    DESCRIPTION "Cohavora - Open-source Audio and Video Meeting Client"
    LANGUAGES C CXX)
set(COHAVORA_DISPLAY_NAME "Cohavora · 开源音视频会议客户端")

if(OHOS OR CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    set(COHAVORA_IS_OHOS ON)
else()
    set(COHAVORA_IS_OHOS OFF)
endif()

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID OR COHAVORA_IS_OHOS OR (APPLE AND CMAKE_SIZEOF_VOID_P))
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR
            "The selected compiler is not targeting the required 64-bit ABI.")
    endif()
endif()
if(WIN32)
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID
            AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|X64|AMD64)$")
        message(FATAL_ERROR
            "Compiler architecture '${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}' "
            "does not match the x64 WebRTC and Qt dependency set.")
    endif()
endif()

if(WIN32)
    set(cohavora_samples_default ON)
else()
    set(cohavora_samples_default OFF)
endif()
option(COHAVORA_BUILD_SAMPLES
    "Build standalone sample applications" ${cohavora_samples_default})
if(APPLE OR COHAVORA_IS_OHOS)
    set(cohavora_meeting_app_default OFF)
else()
    set(cohavora_meeting_app_default ON)
endif()
option(COHAVORA_BUILD_MEETING_APP
    "Build the Qt meeting application" ${cohavora_meeting_app_default})

include(cmake/CohavoraKernelBridgeOptions.cmake)

set(_cohavora_debug_options_default ON)
if(NOT CMAKE_CONFIGURATION_TYPES
        AND CMAKE_BUILD_TYPE MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee]|[Mm][Ii][Nn][Ss][Ii][Zz][Ee][Rr][Ee][Ll])$")
    set(_cohavora_debug_options_default OFF)
endif()
option(COHAVORA_ENABLE_DEBUG_OPTIONS
    "Enable --debug CLI credentials, LIVEKIT_UIA_* test hooks, and debug HTTP endpoint overrides (forced OFF in Release)"
    ${_cohavora_debug_options_default})
unset(_cohavora_debug_options_default)

option(COHAVORA_LINUX_PRODUCT_UI "Build the shared product UI on Linux" OFF)
option(COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED "Enable Linux shared audio after SDK multi-track isolation validation" OFF)
option(COHAVORA_LINUX_HW_ENCODERS "Enable reviewed Linux hardware encoder backends" OFF)
option(COHAVORA_ENABLE_LIBSOXR "Use optional libsoxr backend for AudioResampler when installed" OFF)
if(COHAVORA_LINUX_HW_ENCODERS AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "COHAVORA_LINUX_HW_ENCODERS requires a Linux target")
endif()
if(COHAVORA_BUILD_KERNEL_ONLY)
    set(COHAVORA_BUILD_MEETING_APP OFF)
    set(COHAVORA_BUILD_SAMPLES OFF)
    set(COHAVORA_LINUX_PRODUCT_UI OFF)
    set(COHAVORA_LINUX_HW_ENCODERS OFF)
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Cohavora does not use C++20 named modules; CMake >= 3.28 enables module scanning
# by default under Ninja + C++20, which also synthesizes MSVC std.compat.ixx BMIs
# that inherit target /FI force-includes without Qt include paths.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include(cmake/CohavoraAbi.cmake)
include(cmake/CohavoraCompilerConfig.cmake)
include(cmake/CohavoraMediaDiagnostics.cmake)

# Find Packages via CMake / Vcpkg
find_package(asio CONFIG REQUIRED)
find_package(Protobuf REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

# Optional high-performance native libraries (installed via vcpkg on Windows/desktop;
# safely guarded on cross-compile toolchains until provisioned).
set(_cohavora_has_mimalloc OFF)
add_library(cohavora_mimalloc_runtime INTERFACE)
if(COHAVORA_ENABLE_MIMALLOC)
    find_package(mimalloc CONFIG QUIET)
    if(TARGET mimalloc-static)
        # Restrict static mimalloc and its macro gate to final executables only;
        # never bind static mimalloc into SHARED_LIBRARY (.so) targets using -Wl,-Bsymbolic-functions.
        target_link_libraries(cohavora_mimalloc_runtime INTERFACE
            "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:mimalloc-static>")
        target_compile_definitions(cohavora_mimalloc_runtime INTERFACE
            "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:COHAVORA_HAS_MIMALLOC=1>")
        set(_cohavora_has_mimalloc ON)
    elseif(TARGET mimalloc)
        target_link_libraries(cohavora_mimalloc_runtime INTERFACE
            "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:mimalloc>")
        target_compile_definitions(cohavora_mimalloc_runtime INTERFACE
            "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:COHAVORA_HAS_MIMALLOC=1>")
        set(_cohavora_has_mimalloc ON)
    endif()
endif()

set(_cohavora_has_yyjson OFF)
add_library(cohavora_fast_json INTERFACE)
find_package(yyjson CONFIG QUIET)
if(TARGET yyjson::yyjson)
    target_link_libraries(cohavora_fast_json INTERFACE yyjson::yyjson)
    target_compile_definitions(cohavora_fast_json INTERFACE COHAVORA_HAS_YYJSON=1)
    set(_cohavora_has_yyjson ON)
endif()

set(_cohavora_has_pffft OFF)
add_library(cohavora_pffft_runtime INTERFACE)
find_package(pffft CONFIG QUIET)
if(TARGET pffft::pffft)
    target_link_libraries(cohavora_pffft_runtime INTERFACE pffft::pffft)
    target_compile_definitions(cohavora_pffft_runtime INTERFACE COHAVORA_HAS_PFFFT=1)
    set(_cohavora_has_pffft ON)
endif()

set(_cohavora_has_flatbuffers OFF)
add_library(cohavora_flatbuffers_runtime INTERFACE)
find_package(flatbuffers CONFIG QUIET)
if(TARGET flatbuffers::flatbuffers)
    target_link_libraries(cohavora_flatbuffers_runtime INTERFACE flatbuffers::flatbuffers)
    target_compile_definitions(cohavora_flatbuffers_runtime INTERFACE COHAVORA_HAS_FLATBUFFERS=1)
    set(_cohavora_has_flatbuffers ON)
endif()

message(STATUS
    "[Deps] High-perf libraries: mimalloc=${_cohavora_has_mimalloc}, "
    "yyjson=${_cohavora_has_yyjson}, pffft=${_cohavora_has_pffft}, "
    "flatbuffers=${_cohavora_has_flatbuffers}")
unset(_cohavora_has_mimalloc)
unset(_cohavora_has_yyjson)
unset(_cohavora_has_pffft)
unset(_cohavora_has_flatbuffers)

add_compile_definitions(ASIO_STANDALONE)
if(WIN32)
    add_compile_definitions(
        WIN32 _WINDOWS WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
        NOMINMAX _WINSOCK_DEPRECATED_NO_WARNINGS CRL_USE_WINAPI)
endif()

# Protobuf Generation Setup (LITE_RUNTIME + Arena across all platforms)
set(PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/protos)
set(PROTO_MESSAGE_FILES
    ${PROTO_DIR}/livekit_metrics.proto
    ${PROTO_DIR}/livekit_models.proto
    ${PROTO_DIR}/livekit_rtc.proto
    ${PROTO_DIR}/wrapperspb/wrapperspb.proto
    ${PROTO_DIR}/openmeeting_meeting.proto
)
set(PROTO_FILES
    ${PROTO_DIR}/logger/options.proto
    ${PROTO_MESSAGE_FILES}
)

set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN_DIR})

# Get host protoc executable (explicit override takes precedence when cross-compiling)
set(COHAVORA_HOST_PROTOC "" CACHE FILEPATH
    "Host protoc executable used when cross-compiling")
if(COHAVORA_HOST_PROTOC)
    if(NOT EXISTS "${COHAVORA_HOST_PROTOC}")
        message(FATAL_ERROR
            "COHAVORA_HOST_PROTOC was not found: ${COHAVORA_HOST_PROTOC}")
    endif()
    set(PROTOC_EXE "${COHAVORA_HOST_PROTOC}")
    set(PROTOC_DEPENDENCY "${PROTOC_EXE}")
elseif(NOT CMAKE_CROSSCOMPILING AND TARGET protobuf::protoc)
    set(PROTOC_EXE "$<TARGET_FILE:protobuf::protoc>")
    set(PROTOC_DEPENDENCY protobuf::protoc)
else()
    find_program(PROTOC_EXE NAMES protoc REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    set(PROTOC_DEPENDENCY "${PROTOC_EXE}")
endif()

# Track well-known schemas as file dependencies and pass their roots explicitly
# to protoc. A tool or imported-schema update must invalidate generated output.
set(PROTOBUF_IMPORT_CANDIDATES ${Protobuf_INCLUDE_DIRS})
if(TARGET protobuf::libprotobuf)
    get_target_property(PROTOBUF_TARGET_INCLUDE_DIRS
        protobuf::libprotobuf INTERFACE_INCLUDE_DIRECTORIES)
    if(PROTOBUF_TARGET_INCLUDE_DIRS
            AND NOT PROTOBUF_TARGET_INCLUDE_DIRS MATCHES "-NOTFOUND$")
        list(APPEND PROTOBUF_IMPORT_CANDIDATES ${PROTOBUF_TARGET_INCLUDE_DIRS})
    endif()
endif()

set(PROTOBUF_IMPORT_DIRS)
set(PROTOBUF_IMPORT_FILES)
foreach(PROTOBUF_IMPORT_CANDIDATE IN LISTS PROTOBUF_IMPORT_CANDIDATES)
    if(PROTOBUF_IMPORT_CANDIDATE MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
        set(PROTOBUF_IMPORT_CANDIDATE "${CMAKE_MATCH_1}")
    endif()
    if(EXISTS "${PROTOBUF_IMPORT_CANDIDATE}/google/protobuf/descriptor.proto"
            AND EXISTS "${PROTOBUF_IMPORT_CANDIDATE}/google/protobuf/timestamp.proto")
        list(APPEND PROTOBUF_IMPORT_DIRS "${PROTOBUF_IMPORT_CANDIDATE}")
        list(APPEND PROTOBUF_IMPORT_FILES
            "${PROTOBUF_IMPORT_CANDIDATE}/google/protobuf/descriptor.proto"
            "${PROTOBUF_IMPORT_CANDIDATE}/google/protobuf/timestamp.proto")
    endif()
endforeach()
list(REMOVE_DUPLICATES PROTOBUF_IMPORT_DIRS)
list(REMOVE_DUPLICATES PROTOBUF_IMPORT_FILES)
if(NOT PROTOBUF_IMPORT_FILES)
    message(FATAL_ERROR
        "Protobuf well-known schemas descriptor.proto and timestamp.proto were not found")
endif()

set(PROTOC_IMPORT_ARGUMENTS)
set(PROTOBUF_TIMESTAMP_PROTO "")
foreach(PROTOBUF_IMPORT_DIR IN LISTS PROTOBUF_IMPORT_DIRS)
    list(APPEND PROTOC_IMPORT_ARGUMENTS "--proto_path=${PROTOBUF_IMPORT_DIR}")
    if(NOT PROTOBUF_TIMESTAMP_PROTO AND EXISTS "${PROTOBUF_IMPORT_DIR}/google/protobuf/timestamp.proto")
        set(PROTOBUF_TIMESTAMP_PROTO "${PROTOBUF_IMPORT_DIR}/google/protobuf/timestamp.proto")
    endif()
endforeach()

# Under LITE_RUNTIME, custom field options in logger/options.proto exist only in
# the offline descriptor set and have zero runtime reflection dependencies.
# Emit a minimal header stub so generated headers that #include "logger/options.pb.h"
# compile cleanly without pulling full descriptor.proto / libprotobuf.
file(CONFIGURE OUTPUT "${GEN_DIR}/logger/options.pb.h"
    CONTENT "// LITE_RUNTIME stub: compile-time logger options are stored in cohavora_schemas.desc.\n#pragma once\n"
    @ONLY
    NEWLINE_STYLE LF)

# Custom command to generate LITE_RUNTIME + Arena protobuf sources and offline descriptor set
set(PROTO_SRCS
    ${GEN_DIR}/google/protobuf/timestamp.pb.cc
    ${GEN_DIR}/livekit_metrics.pb.cc
    ${GEN_DIR}/livekit_models.pb.cc
    ${GEN_DIR}/livekit_rtc.pb.cc
    ${GEN_DIR}/wrapperspb/wrapperspb.pb.cc
    ${GEN_DIR}/openmeeting_meeting.pb.cc
)
set(PROTO_HDRS
    ${GEN_DIR}/google/protobuf/timestamp.pb.h
    ${GEN_DIR}/livekit_metrics.pb.h
    ${GEN_DIR}/livekit_models.pb.h
    ${GEN_DIR}/livekit_rtc.pb.h
    ${GEN_DIR}/wrapperspb/wrapperspb.pb.h
    ${GEN_DIR}/openmeeting_meeting.pb.h
)
set(PROTO_DESCRIPTOR_SET "${GEN_DIR}/cohavora_schemas.desc")

add_custom_command(
    OUTPUT ${PROTO_SRCS} ${PROTO_HDRS} ${PROTO_DESCRIPTOR_SET}
    COMMAND ${PROTOC_EXE}
        --proto_path=${PROTO_DIR}
        ${PROTOC_IMPORT_ARGUMENTS}
        --cpp_out=lite:${GEN_DIR}
        --descriptor_set_out=${PROTO_DESCRIPTOR_SET}
        --include_imports
        ${PROTO_MESSAGE_FILES}
        ${PROTOBUF_TIMESTAMP_PROTO}
    DEPENDS ${PROTO_FILES} ${PROTOBUF_IMPORT_FILES} ${PROTOC_DEPENDENCY}
    COMMENT "Generating LITE_RUNTIME + Arena C++ Protobuf files and offline descriptor set"
    VERBATIM
)

# source_group is directory-scoped, so Qt target directories call this helper.
# Static plugin imports are supplied transitively through INTERFACE_SOURCES.
function(cohavora_group_qt_generated_sources)
    source_group("Generated Files" REGULAR_EXPRESSION
        [[.*mocs_compilation.*|.*Qt[56](Gui|Widgets)_[^/\\]*_Import\.cpp$]])
endfunction()
cohavora_group_qt_generated_sources()

# Project Local Dependencies Directory (./deps)
if(NOT DEFINED DEPS_DIR)
    set(DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps")
endif()

# WebRTC Root Directory
if(COHAVORA_IS_OHOS)
    if(DEFINED OHOS_ARCH AND NOT OHOS_ARCH STREQUAL "")
        if(OHOS_ARCH STREQUAL "x86_64")
            set(cohavora_ohos_webrtc_arch "x86_64")
        elseif(OHOS_ARCH MATCHES "^(arm64-v8a|arm64|aarch64)$")
            set(cohavora_ohos_webrtc_arch "arm64")
        else()
            message(FATAL_ERROR "Unsupported OHOS_ARCH '${OHOS_ARCH}'; only 64-bit arm64-v8a and x86_64 are supported")
        endif()
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
        set(cohavora_ohos_webrtc_arch "x86_64")
    else()
        set(cohavora_ohos_webrtc_arch "arm64")
    endif()
endif()

if(NOT DEFINED WEBRTC_ROOT)
    if(DEFINED ENV{WEBRTC_ROOT})
        set(WEBRTC_ROOT "$ENV{WEBRTC_ROOT}")
    elseif(ANDROID AND EXISTS "${DEPS_DIR}/webrtc-android-arm64")
        set(WEBRTC_ROOT "${DEPS_DIR}/webrtc-android-arm64")
    elseif(COHAVORA_IS_OHOS AND EXISTS "${DEPS_DIR}/webrtc-ohos-${cohavora_ohos_webrtc_arch}")
        set(WEBRTC_ROOT "${DEPS_DIR}/webrtc-ohos-${cohavora_ohos_webrtc_arch}")
    else()
        set(WEBRTC_ROOT "${DEPS_DIR}/webrtc")
    endif()
endif()

include(cmake/CohavoraWhiteboardModel.cmake)
include(cmake/CohavoraBusinessCore.cmake)
include(cmake/CohavoraBusinessC.cmake)
include(cmake/CohavoraAutomationWs.cmake)
if(APPLE)
    enable_language(OBJCXX)
endif()
include(cmake/CohavoraPlugins.cmake)
include(cmake/CohavoraKernel.cmake)

if(WIN32)
    set(WEBRTC_DEBUG_LIB "${WEBRTC_ROOT}/lib/Debug/webrtc.lib")
    set(WEBRTC_RELEASE_LIB "${WEBRTC_ROOT}/lib/Release/webrtc.lib")
    set(WEBRTC_DEBUG_PREFIX_DIR "${WEBRTC_ROOT}/include/boringssl-prefix/Debug")
    set(WEBRTC_RELEASE_PREFIX_DIR "${WEBRTC_ROOT}/include/boringssl-prefix/Release")
    set(WEBRTC_DEBUG_GENERATED_DIR "${WEBRTC_ROOT}/include/out-x64-debug/gen")
    set(WEBRTC_RELEASE_GENERATED_DIR "${WEBRTC_ROOT}/include/out-x64-release/gen")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(WEBRTC_DEBUG_LIB "${WEBRTC_ROOT}/lib/Debug/libwebrtc.a")
    set(WEBRTC_RELEASE_LIB "${WEBRTC_ROOT}/lib/Release/libwebrtc.a")
    set(WEBRTC_DEBUG_PREFIX_DIR "${WEBRTC_ROOT}/prefix/Debug")
    set(WEBRTC_RELEASE_PREFIX_DIR "${WEBRTC_ROOT}/prefix/Release")
    set(WEBRTC_DEBUG_GENERATED_DIR "${WEBRTC_ROOT}/generated/Debug")
    set(WEBRTC_RELEASE_GENERATED_DIR "${WEBRTC_ROOT}/generated/Release")
elseif(ANDROID OR APPLE OR COHAVORA_IS_OHOS)
    set(WEBRTC_DEBUG_LIB "${WEBRTC_ROOT}/lib/Debug/libwebrtc.a")
    set(WEBRTC_RELEASE_LIB "${WEBRTC_ROOT}/lib/Release/libwebrtc.a")
    set(WEBRTC_DEBUG_PREFIX_DIR "${WEBRTC_ROOT}/prefix/Debug")
    set(WEBRTC_RELEASE_PREFIX_DIR "${WEBRTC_ROOT}/prefix/Release")
    set(WEBRTC_DEBUG_GENERATED_DIR "${WEBRTC_ROOT}/generated/Debug")
    set(WEBRTC_RELEASE_GENERATED_DIR "${WEBRTC_ROOT}/generated/Release")
else()
    message(FATAL_ERROR "No WebRTC SDK integration for ${CMAKE_SYSTEM_NAME}")
endif()

if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug")
    set(WEBRTC_SELECTED_DEBUG_LIB "${WEBRTC_DEBUG_LIB}")
    set(WEBRTC_SELECTED_DEBUG_GENERATED_DIR "${WEBRTC_DEBUG_GENERATED_DIR}")
else()
    set(WEBRTC_SELECTED_DEBUG_LIB "${WEBRTC_RELEASE_LIB}")
    set(WEBRTC_SELECTED_DEBUG_GENERATED_DIR "${WEBRTC_RELEASE_GENERATED_DIR}")
endif()

set(WEBRTC_REQUIRED_PATHS
    "${WEBRTC_ROOT}/include/api/peer_connection_interface.h"
    "${WEBRTC_ROOT}/include/api/video/i420_buffer.h"
    "${WEBRTC_ROOT}/include/third_party/libyuv/include/libyuv.h"
    "${WEBRTC_DEBUG_PREFIX_DIR}/boringssl_prefix_symbols.h"
    "${WEBRTC_RELEASE_PREFIX_DIR}/boringssl_prefix_symbols.h"
    "${WEBRTC_DEBUG_GENERATED_DIR}/build/chromeos_buildflags.h"
    "${WEBRTC_RELEASE_GENERATED_DIR}/build/chromeos_buildflags.h"
    "${WEBRTC_DEBUG_LIB}"
    "${WEBRTC_RELEASE_LIB}")

if(WIN32)
    list(APPEND WEBRTC_REQUIRED_PATHS
        "${WEBRTC_ROOT}/include/modules/video_coding/codecs/external/amf_hevc_level_limits.h")
endif()
if(WIN32)
    list(APPEND WEBRTC_REQUIRED_PATHS
        "${WEBRTC_ROOT}/include/third_party/boringssl/src/include/openssl/ssl.h")
elseif(EXISTS "${WEBRTC_ROOT}/include/boringssl/openssl/ssl.h")
    list(APPEND WEBRTC_REQUIRED_PATHS
        "${WEBRTC_ROOT}/include/boringssl/openssl/ssl.h")
else()
    list(APPEND WEBRTC_REQUIRED_PATHS
        "${WEBRTC_ROOT}/include/third_party/boringssl/src/include/openssl/ssl.h")
endif()
set(WEBRTC_MISSING_PATHS)
foreach(WEBRTC_REQUIRED_PATH IN LISTS WEBRTC_REQUIRED_PATHS)
    if(NOT EXISTS "${WEBRTC_REQUIRED_PATH}")
        list(APPEND WEBRTC_MISSING_PATHS "${WEBRTC_REQUIRED_PATH}")
    endif()
endforeach()
if(WEBRTC_MISSING_PATHS)
    list(JOIN WEBRTC_MISSING_PATHS "\n  - " WEBRTC_MISSING_DETAILS)
    message(FATAL_ERROR
        "The selected WebRTC SDK is incomplete:\n  - ${WEBRTC_MISSING_DETAILS}")
endif()

message(STATUS "[WebRTC] Using Debug Library   : ${WEBRTC_DEBUG_LIB}")
message(STATUS "[WebRTC] Using Release Library : ${WEBRTC_RELEASE_LIB}")
message(STATUS
    "[WebRTC] Debug configuration selects: ${WEBRTC_SELECTED_DEBUG_LIB}")

# Certification is tied to the tested binary, not a format enum or package name.
# An SDK upgrade falls back until its allocation/release contract is re-audited.
file(SHA256 "${WEBRTC_RELEASE_LIB}" retained_vp8_sdk_hash)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WEBRTC_RELEASE_LIB}")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED)
    # Native ADM ownership, codec rebuilding and disabled-source transitions
    # are verified against this Release archive. Older SDKs can leak audio
    # between tracks even when the application's source routing is correct.
    if(NOT retained_vp8_sdk_hash STREQUAL
            "c97897128ed8735875c149a578af1c33075813e26648aa370ea800f973015105"
       AND NOT retained_vp8_sdk_hash STREQUAL
            "f4c5ebfbf50a609b8f4f3e22e246b911cec9eecea66606a27a94836f0f25e202"
       AND NOT retained_vp8_sdk_hash STREQUAL
            "35c7a45caf749d1825ee3b4019e6a2ab1afb4d16fe5b96bb029b7a230280d8a2"
       AND NOT retained_vp8_sdk_hash STREQUAL
            "ed2603a8f1b150f4445120046884a1671098f8bc20a45e1dbdd75a0f04f30a64"
       AND NOT retained_vp8_sdk_hash STREQUAL
            "dd1fd38aa911fdf949b309f21e23fd522f7530b791e9b29572f1d66b11a5f601")
        message(FATAL_ERROR
            "Linux system audio requires a validated audio-isolation Release SDK. "
            "Use that SDK or set COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=OFF.")
    endif()
    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug"
            AND (CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_CONFIGURATION_TYPES))
        message(FATAL_ERROR
            "Linux system audio has not been behaviorally validated with the Debug SDK. "
            "Select Release dependency ABI or disable COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED.")
    endif()
endif()
# These exact Release archives use the audited VP8 pool/refcount ownership.
if(retained_vp8_sdk_hash STREQUAL "5f0cf912e593c9a279ee61a7e41400e38d633d0a8921216bed76cfd00d8b9022"
        OR retained_vp8_sdk_hash STREQUAL "e137514da1b5a61cb42657c11a66c2c65174900e6a1876dcf42a5d04a9127968"
        OR retained_vp8_sdk_hash STREQUAL "6a625fc50e05e4845ac3fe2fe69d2570c23b6df99b592abbf739f3b5d85db533"
        OR retained_vp8_sdk_hash STREQUAL "c54378891a25c62be43e94ae72356de8436d8f4787c9f469705c24e9e1ce6029"
        OR retained_vp8_sdk_hash STREQUAL "86fb139c202b0e6940751a26973c14f2c730efe3e210faa50705d94cf6e68716")
    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug")
        set_property(SOURCE src/rtc/retained_vp8_decoder.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            "$<$<NOT:$<CONFIG:Debug>>:COHAVORA_CERTIFIED_VP8=1>")
    else()
        set_property(SOURCE src/rtc/retained_vp8_decoder.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            COHAVORA_CERTIFIED_VP8=1)
    endif()
endif()

# Only this Windows Release SDK was probed for VP8 native decode granularity.
if(WIN32 AND retained_vp8_sdk_hash STREQUAL "86fb139c202b0e6940751a26973c14f2c730efe3e210faa50705d94cf6e68716")
    set_property(SOURCE src/telemetry/stats_collector.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        "$<$<OR:$<NOT:$<CONFIG:Debug>>,$<NOT:$<STREQUAL:${COHAVORA_DEBUG_DEPENDENCY_ABI},Debug>>>:COHAVORA_VP8_DECODE_RESOLUTION_US=1000>")
endif()

# The packaged WebRTC archive already prefixes its internal BoringSSL symbols.
# Consumers must keep using the application's OpenSSL headers because public
# ASIO SSL objects cross target boundaries. The prefix kit remains a required
# package artifact for rebuilding WebRTC, but is not a consumer compile option.
add_library(cohavora_webrtc_sdk INTERFACE)
set(COHAVORA_WEBRTC_PACKAGE_PROFILE "" CACHE FILEPATH
    "Reviewed profile for a separately built WebRTC SDK")
include(cmake/CohavoraWebRtcPackage.cmake)
if(WIN32 AND NOT COHAVORA_BUILD_KERNEL_ONLY AND COHAVORA_WEBRTC_HAS_BACKEND_ENCODERS)
    # Desktop builds compile Windows hardware encoder probing/backends in webrtc_manager.cpp,
    # whose webrtc.lib objects reference D3D11/DXGI. Kernel-only builds omit
    # COHAVORA_HAS_BACKEND_ENCODERS and link zero D3D11/DXGI libraries.
    target_link_libraries(cohavora_kernel_rtc PRIVATE d3d11 dxgi)
endif()
if(TARGET cohavora_desktop_media AND WIN32 AND COHAVORA_WEBRTC_HAS_BACKEND_ENCODERS)
    # The default SDK has no external encoder API. Add AMF only after the
    # reviewed codec package and its linked archives have been verified.
    target_sources(cohavora_desktop_media PRIVATE
        src/rtc/d3d11_amf_video_encoder.cpp
        src/rtc/d3d11_amf_video_encoder.h)
endif()
if(NOT COHAVORA_BUILD_KERNEL_ONLY AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_HW_ENCODERS)
    target_sources(cohavora_kernel_rtc PRIVATE
        src/rtc/linux/linux_encoder_probe_worker.h
        src/rtc/linux/linux_video_encoder.cpp
        src/rtc/linux/linux_video_encoder.h)
endif()
include(cmake/CohavoraH265Decoder.cmake)
set(COHAVORA_E2EE_BACKEND_PACKAGE_DIR "" CACHE PATH "Reviewed native E2EE overlay package directory")
set(COHAVORA_E2EE_BACKEND_PROFILE "" CACHE FILEPATH
    "Reviewed profile for a separately paired native E2EE overlay")
set(COHAVORA_E2EE_PATCH_DIR "" CACHE PATH "Isolated, fingerprinted E2EE backend repair for validation")
set(COHAVORA_E2EE_MEDIA_GUARD_DIR "" CACHE PATH "Pinned native required-encryption channel guards")
option(COHAVORA_ALLOW_UNVERIFIED_E2EE_PLATFORM
    "Allow bring-up builds with an E2EE overlay whose platform behavioral admission is not yet verified"
    OFF)
if(NOT WIN32 AND NOT COHAVORA_E2EE_BACKEND_PACKAGE_DIR AND
   (COHAVORA_E2EE_PATCH_DIR OR COHAVORA_E2EE_MEDIA_GUARD_DIR) AND
   NOT COHAVORA_ALLOW_UNVERIFIED_E2EE_PLATFORM)
    message(FATAL_ERROR
        "Direct non-Windows E2EE patch/guard paths without a reviewed COHAVORA_E2EE_BACKEND_PACKAGE_DIR require COHAVORA_ALLOW_UNVERIFIED_E2EE_PLATFORM=ON")
endif()
if(COHAVORA_E2EE_BACKEND_PACKAGE_DIR)
    include(cmake/CohavoraE2eeBackendPackage.cmake)
endif()
if(COHAVORA_E2EE_PATCH_DIR)
    foreach(repair_file frame_crypto_transformer.cc include/api/crypto/frame_crypto_transformer.h manifest.json)
        if(NOT EXISTS "${COHAVORA_E2EE_PATCH_DIR}/${repair_file}")
            message(FATAL_ERROR "Incomplete E2EE repair: ${repair_file}")
        endif()
    endforeach()
    file(READ "${COHAVORA_E2EE_PATCH_DIR}/manifest.json" repair_manifest)
    string(JSON repair_expected_source GET "${repair_manifest}" source_sha256)
    string(JSON repair_expected_header GET "${repair_manifest}" header_sha256)
    file(SHA256 "${COHAVORA_E2EE_PATCH_DIR}/frame_crypto_transformer.cc" repair_actual_source)
    file(SHA256 "${COHAVORA_E2EE_PATCH_DIR}/include/api/crypto/frame_crypto_transformer.h" repair_actual_header)
    if(NOT repair_actual_source STREQUAL repair_expected_source OR
       NOT repair_actual_header STREQUAL repair_expected_header)
        message(FATAL_ERROR "E2EE repair inputs do not match their manifest")
    endif()
    if(EXISTS "${WEBRTC_ROOT}/include/third_party/boringssl/src/include")
        set(cohavora_e2ee_boringssl_inc "${WEBRTC_ROOT}/include/third_party/boringssl/src/include")
    else()
        set(cohavora_e2ee_boringssl_inc "${WEBRTC_ROOT}/include/boringssl")
    endif()
    add_library(cohavora_e2ee_backend_repair OBJECT
        "${COHAVORA_E2EE_PATCH_DIR}/frame_crypto_transformer.cc")
    target_compile_features(cohavora_e2ee_backend_repair PRIVATE cxx_std_20)
    target_compile_definitions(cohavora_e2ee_backend_repair PRIVATE BORINGSSL_PREFIX=cohavora_bssl)
    target_include_directories(cohavora_e2ee_backend_repair BEFORE PRIVATE
        "${COHAVORA_E2EE_PATCH_DIR}/include"
        "${cohavora_e2ee_boringssl_inc}"
        "${WEBRTC_ROOT}/include/third_party/abseil-cpp"
        "$<$<CONFIG:Debug>:${WEBRTC_DEBUG_PREFIX_DIR}>"
        "$<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_PREFIX_DIR}>")
    target_link_libraries(cohavora_e2ee_backend_repair PRIVATE cohavora_webrtc_sdk)
    # Link the replacement object directly before archive resolution. Keep its
    # BoringSSL headers/defines private; application ASIO uses OpenSSL.
    # Keep replacements as direct final-link inputs. Placing them inside the
    # core archive lets WebRTC's archive satisfy its own internal references
    # first, silently selecting the original channel implementation.
    target_sources(cohavora_kernel_rtc INTERFACE $<TARGET_OBJECTS:cohavora_e2ee_backend_repair>)
    target_include_directories(cohavora_kernel_rtc BEFORE PUBLIC "${COHAVORA_E2EE_PATCH_DIR}/include")
endif()
if(COHAVORA_E2EE_MEDIA_GUARD_DIR)
    if(NOT COHAVORA_E2EE_PATCH_DIR)
        message(FATAL_ERROR "E2EE media guard requires the repaired crypto backend")
    endif()
    file(READ "${COHAVORA_E2EE_MEDIA_GUARD_DIR}/media-guard-manifest.json" guard_manifest)
    set(guard_sources)
    foreach(guard_file channel_receive.cc channel_send.cc rtp_video_stream_receiver2.cc rtp_sender_video.cc)
        string(JSON guard_expected GET "${guard_manifest}" outputs "${guard_file}")
        file(SHA256 "${COHAVORA_E2EE_MEDIA_GUARD_DIR}/${guard_file}" guard_actual)
        if(NOT guard_actual STREQUAL guard_expected)
            message(FATAL_ERROR "E2EE media guard fingerprint mismatch: ${guard_file}")
        endif()
        list(APPEND guard_sources "${COHAVORA_E2EE_MEDIA_GUARD_DIR}/${guard_file}")
    endforeach()
    target_sources(cohavora_e2ee_backend_repair PRIVATE ${guard_sources})
    target_include_directories(cohavora_e2ee_backend_repair PRIVATE
        "${WEBRTC_ROOT}/include/third_party/perfetto/include"
        "$<$<CONFIG:Debug>:${WEBRTC_SELECTED_DEBUG_GENERATED_DIR}/third_party/perfetto/build_config>"
        "$<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_GENERATED_DIR}/third_party/perfetto/build_config>"
        "$<$<CONFIG:Debug>:${WEBRTC_SELECTED_DEBUG_GENERATED_DIR}/third_party/perfetto>"
        "$<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_GENERATED_DIR}/third_party/perfetto>")
    target_compile_definitions(cohavora_kernel_rtc PRIVATE COHAVORA_E2EE_MEDIA_GUARD=1)
endif()
target_include_directories(cohavora_webrtc_sdk SYSTEM BEFORE INTERFACE
    "$<$<CONFIG:Debug>:${WEBRTC_SELECTED_DEBUG_GENERATED_DIR}>"
    "$<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_GENERATED_DIR}>"
    "${WEBRTC_ROOT}/include"
    "${WEBRTC_ROOT}/include/third_party/libyuv/include")
target_link_libraries(cohavora_webrtc_sdk INTERFACE
    $<$<CONFIG:Debug>:${WEBRTC_SELECTED_DEBUG_LIB}>
    $<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_LIB}>)
if(COHAVORA_WEBRTC_HAS_X265_ENCODER)
    # GNU archive resolution needs x265 after the WebRTC archive that uses it.
    foreach(archive IN LISTS cohavora_webrtc_debug_external_archives)
        target_link_libraries(cohavora_webrtc_sdk INTERFACE
            "$<$<CONFIG:Debug>:${archive}>")
    endforeach()
    foreach(archive IN LISTS cohavora_webrtc_Release_external_archives)
        target_link_libraries(cohavora_webrtc_sdk INTERFACE
            "$<$<NOT:$<CONFIG:Debug>>:${archive}>")
    endforeach()
endif()

if(WIN32)
    add_compile_definitions(
        WEBRTC_WIN NOMINMAX RTC_DISABLE_CHECK_MSG=1
        RTC_DISABLE_CHECKING=1 RTC_NO_UNIQUE_ADDRESS=)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_definitions(WEBRTC_POSIX WEBRTC_LINUX)
    find_package(Threads REQUIRED)
    find_package(X11 REQUIRED)
    target_link_libraries(cohavora_webrtc_sdk INTERFACE
        Threads::Threads ${CMAKE_DL_LIBS} rt X11::X11)
    if(NOT COHAVORA_BUILD_KERNEL_ONLY)
        find_library(COHAVORA_GIO_LIBRARY NAMES gio-2.0 libgio-2.0.so.0 REQUIRED)
        find_library(COHAVORA_GOBJECT_LIBRARY NAMES gobject-2.0 libgobject-2.0.so.0 REQUIRED)
        find_library(COHAVORA_GLIB_LIBRARY NAMES glib-2.0 libglib-2.0.so.0 REQUIRED)
        target_link_libraries(cohavora_webrtc_sdk INTERFACE
            "${COHAVORA_GIO_LIBRARY}"
            "${COHAVORA_GOBJECT_LIBRARY}"
            "${COHAVORA_GLIB_LIBRARY}")
    endif()
    if(COHAVORA_LINUX_PRODUCT_UI AND TARGET cohavora_desktop_media)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(COHAVORA_SCREENCAST REQUIRED IMPORTED_TARGET
            gio-unix-2.0 "libpipewire-0.3>=0.3.48" libspa-0.2)
        pkg_check_modules(COHAVORA_PULSE REQUIRED IMPORTED_TARGET libpulse)
        target_link_libraries(cohavora_desktop_media PRIVATE PkgConfig::COHAVORA_SCREENCAST)
        target_link_libraries(cohavora_desktop_media PRIVATE PkgConfig::COHAVORA_PULSE)
        if(COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED)
            set_property(SOURCE src/media/linux/system_audio_capture.cpp APPEND PROPERTY
                COMPILE_DEFINITIONS COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=1)
        endif()
    endif()
elseif(ANDROID)
    add_compile_definitions(WEBRTC_POSIX WEBRTC_ANDROID)
    option(COHAVORA_ANDROID_NATIVE_H264 "Enable MediaCodec H.264 native receive on Android" ON)
    target_sources(cohavora_kernel_rtc PRIVATE
        src/rtc/android/android_decoder_catalog.cpp
        src/rtc/android/audio_device_android.cpp
        src/rtc/android/h264_mediacodec_encoder.cpp
        src/rtc/android/native_frame_painter.cpp
        src/rtc/android/native_image_reader.cpp
        src/rtc/android/surface_video_codec.cpp)
    if(COHAVORA_ANDROID_NATIVE_H264)
        target_sources(cohavora_kernel_rtc PRIVATE
            src/rtc/android/android_hevc_software_decoder.cpp
            src/rtc/android/h264_surface_decoder.cpp)
        target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_ANDROID_NATIVE_H264=1)
    endif()
    set_source_files_properties(
        src/rtc/android/android_decoder_catalog.cpp
        src/rtc/android/android_hevc_software_decoder.cpp
        src/rtc/android/h264_mediacodec_encoder.cpp
        src/rtc/android/h264_surface_decoder.cpp
        src/rtc/android/native_frame_painter.cpp
        src/rtc/android/native_image_reader.cpp
        src/rtc/android/surface_video_codec.cpp
        PROPERTIES COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__)
    find_package(Threads REQUIRED)
    find_library(COHAVORA_ANDROID_LOG_LIB log REQUIRED)
    find_library(COHAVORA_ANDROID_LIB android REQUIRED)
    find_library(COHAVORA_ANDROID_OPENSLES_LIB OpenSLES REQUIRED)
    find_library(COHAVORA_ANDROID_MEDIA_LIB mediandk REQUIRED)
    find_library(COHAVORA_ANDROID_EGL_LIB EGL REQUIRED)
    find_library(COHAVORA_ANDROID_GLES_LIB GLESv2 REQUIRED)
    target_link_libraries(cohavora_webrtc_sdk INTERFACE
        Threads::Threads
        ${CMAKE_DL_LIBS}
        m
        "${COHAVORA_ANDROID_LOG_LIB}"
        "${COHAVORA_ANDROID_LIB}"
        "${COHAVORA_ANDROID_OPENSLES_LIB}"
        "${COHAVORA_ANDROID_MEDIA_LIB}"
        "${COHAVORA_ANDROID_EGL_LIB}"
        "${COHAVORA_ANDROID_GLES_LIB}")
    target_link_options(cohavora_kernel_rtc INTERFACE "-Wl,-z,max-page-size=16384")
elseif(APPLE)
    enable_language(OBJCXX)
    add_compile_definitions(WEBRTC_POSIX WEBRTC_MAC)
    find_package(Threads REQUIRED)
    target_link_libraries(cohavora_webrtc_sdk INTERFACE
        Threads::Threads
        ${CMAKE_DL_LIBS}
        "-framework Foundation"
        "-framework Security"
        "-framework CoreFoundation")
    if(IOS)
        add_compile_definitions(WEBRTC_IOS)
    endif()
elseif(COHAVORA_IS_OHOS)
    add_compile_definitions(WEBRTC_POSIX WEBRTC_LINUX WEBRTC_OHOS)
    target_sources(cohavora_kernel_rtc PRIVATE
        src/rtc/ohos/audio_device_ohos.cpp
        src/rtc/ohos/ohos_avcodec_video_decoder.cpp
        src/rtc/ohos/ohos_avcodec_video_encoder.cpp
        src/rtc/ohos/ohos_camera_capture.cpp
        src/rtc/ohos/ohos_native_frame_painter.cpp
        src/rtc/ohos/ohos_native_image_reader.cpp
        src/rtc/ohos/ohos_screen_capture.cpp
        src/rtc/ohos/ohos_tls_bridge.cpp
        src/rtc/ohos/ohos_xcomponent_renderer.cpp)
    target_include_directories(cohavora_kernel_rtc PRIVATE
        "${PROJECT_SOURCE_DIR}/src/kernel_c")
    find_package(Threads REQUIRED)
    find_library(COHAVORA_OHOS_HILOG_LIB hilog_ndk.z REQUIRED)
    find_library(COHAVORA_OHOS_AUDIO_LIB ohaudio REQUIRED)
    find_library(COHAVORA_OHOS_CAMERA_LIB ohcamera REQUIRED)
    find_library(COHAVORA_OHOS_MEDIA_CODECBASE_LIB native_media_codecbase REQUIRED)
    find_library(COHAVORA_OHOS_MEDIA_CORE_LIB native_media_core REQUIRED)
    find_library(COHAVORA_OHOS_MEDIA_VENC_LIB native_media_venc REQUIRED)
    find_library(COHAVORA_OHOS_MEDIA_VDEC_LIB native_media_vdec REQUIRED)
    find_library(COHAVORA_OHOS_SCREENCAP_LIB native_avscreen_capture REQUIRED)
    find_library(COHAVORA_OHOS_NATIVE_IMAGE_LIB native_image REQUIRED)
    find_library(COHAVORA_OHOS_NATIVE_BUFFER_LIB native_buffer REQUIRED)
    find_library(COHAVORA_OHOS_NATIVE_WINDOW_LIB native_window REQUIRED)
    find_library(COHAVORA_OHOS_NATIVE_VSYNC_LIB native_vsync REQUIRED)
    find_library(COHAVORA_OHOS_ACE_NDK_LIB ace_ndk.z REQUIRED)
    find_library(COHAVORA_OHOS_QOS_LIB qos REQUIRED)
    find_library(COHAVORA_OHOS_NATIVE_FENCE_LIB native_fence REQUIRED)
    find_library(COHAVORA_OHOS_NET_SSL_LIB net_ssl REQUIRED)
    find_library(COHAVORA_OHOS_EGL_LIB EGL REQUIRED)
    # HarmonyOS libEGL updates thread-local GL hooks in libGLESv3.so (all GLES 2/3 entrypoints);
    # libGLESv2.so is a separate stub whose dispatch table stays unbound on HarmonyOS NEXT.
    find_library(COHAVORA_OHOS_GLES3_LIB GLESv3 REQUIRED)
    target_link_libraries(cohavora_webrtc_sdk INTERFACE
        Threads::Threads
        ${CMAKE_DL_LIBS}
        "${COHAVORA_OHOS_HILOG_LIB}"
        "${COHAVORA_OHOS_AUDIO_LIB}"
        "${COHAVORA_OHOS_CAMERA_LIB}"
        "${COHAVORA_OHOS_MEDIA_CODECBASE_LIB}"
        "${COHAVORA_OHOS_MEDIA_CORE_LIB}"
        "${COHAVORA_OHOS_MEDIA_VENC_LIB}"
        "${COHAVORA_OHOS_MEDIA_VDEC_LIB}"
        "${COHAVORA_OHOS_SCREENCAP_LIB}"
        "${COHAVORA_OHOS_NATIVE_IMAGE_LIB}"
        "${COHAVORA_OHOS_NATIVE_BUFFER_LIB}"
        "${COHAVORA_OHOS_NATIVE_WINDOW_LIB}"
        "${COHAVORA_OHOS_NATIVE_VSYNC_LIB}"
        "${COHAVORA_OHOS_ACE_NDK_LIB}"
        "${COHAVORA_OHOS_QOS_LIB}"
        "${COHAVORA_OHOS_NATIVE_FENCE_LIB}"
        "${COHAVORA_OHOS_NET_SSL_LIB}"
        "${COHAVORA_OHOS_EGL_LIB}"
        "${COHAVORA_OHOS_GLES3_LIB}")
    target_compile_options(cohavora_kernel_rtc PRIVATE
        -Werror=unguarded-availability)
    set_source_files_properties(
        src/rtc/ohos/audio_device_ohos.cpp
        src/rtc/ohos/ohos_avcodec_video_decoder.cpp
        src/rtc/ohos/ohos_avcodec_video_encoder.cpp
        src/rtc/ohos/ohos_camera_capture.cpp
        src/rtc/ohos/ohos_native_frame_painter.cpp
        src/rtc/ohos/ohos_native_image_reader.cpp
        src/rtc/ohos/ohos_screen_capture.cpp
        src/rtc/ohos/ohos_tls_bridge.cpp
        src/rtc/ohos/ohos_xcomponent_renderer.cpp
        PROPERTIES COMPILE_OPTIONS "-Werror=deprecated-declarations")
endif()

target_link_libraries(cohavora_kernel_rtc PRIVATE
    cohavora_webrtc_sdk)
if(TARGET cohavora_desktop_media)
    target_link_libraries(cohavora_desktop_media PRIVATE
        cohavora_webrtc_sdk)
endif()
if(COHAVORA_ENABLE_LIBSOXR)
    find_path(SOXR_INCLUDE_DIR NAMES soxr.h)
    find_library(SOXR_LIBRARY NAMES soxr)
    if(SOXR_INCLUDE_DIR AND SOXR_LIBRARY)
        target_include_directories(cohavora_kernel_rtc PRIVATE "${SOXR_INCLUDE_DIR}")
        target_link_libraries(cohavora_kernel_rtc PRIVATE "${SOXR_LIBRARY}")
        target_compile_definitions(cohavora_kernel_rtc PRIVATE COHAVORA_HAS_LIBSOXR=1)
        message(STATUS "[AudioResampler] Optional libsoxr enabled: ${SOXR_LIBRARY}")
    else()
        message(WARNING "COHAVORA_ENABLE_LIBSOXR=ON but libsoxr was not found; falling back to WebRTC SincResampler")
    endif()
endif()

if(COHAVORA_BUILD_JNI OR COHAVORA_BUILD_OHOS_NAPI OR COHAVORA_BUILD_MEETING_APP)
    find_package(WebP CONFIG QUIET)
endif()

include(cmake/CohavoraKernelC.cmake)
include(cmake/CohavoraKernelJni.cmake)
include(cmake/CohavoraOhosNapi.cmake)
if(IOS)
    add_subdirectory(samples/ios_kernel_host)
endif()

if(COHAVORA_BUILD_SAMPLES)
    add_subdirectory(samples)
endif()

if(COHAVORA_BUILD_MEETING_APP)
find_package(WebP CONFIG REQUIRED)
if(WIN32)
if(NOT DEFINED TDESKTOP_LIBS_DIR)
    if(DEFINED ENV{TDESKTOP_LIBS_DIR})
        set(TDESKTOP_LIBS_DIR "$ENV{TDESKTOP_LIBS_DIR}")
    else()
        set(TDESKTOP_LIBS_DIR "${DEPS_DIR}/Libraries/win64")
    endif()
endif()

if(NOT DEFINED QT_PATH OR QT_PATH STREQUAL "")
    set(QT_PATH "${TDESKTOP_LIBS_DIR}/Qt-6.11.0")
endif()
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/build/prepare/libraries-required.txt"
    COHAVORA_LIBRARIES_REQUIRED_FILES REGEX "^[^#].+")
set(COHAVORA_LIBRARIES_MISSING_PATHS)
foreach(COHAVORA_LIBRARY_REQUIRED_FILE IN LISTS COHAVORA_LIBRARIES_REQUIRED_FILES)
    if(NOT EXISTS "${TDESKTOP_LIBS_DIR}/${COHAVORA_LIBRARY_REQUIRED_FILE}")
        list(APPEND COHAVORA_LIBRARIES_MISSING_PATHS
            "${TDESKTOP_LIBS_DIR}/${COHAVORA_LIBRARY_REQUIRED_FILE}")
    endif()
endforeach()
if(COHAVORA_LIBRARIES_MISSING_PATHS)
    list(JOIN COHAVORA_LIBRARIES_MISSING_PATHS
        "\n  - " COHAVORA_LIBRARIES_MISSING_DETAILS)
    message(FATAL_ERROR
        "The selected Qt/third-party dependency tree is incomplete:\n"
        "  - ${COHAVORA_LIBRARIES_MISSING_DETAILS}\n"
        "Run build/prepare/win.bat with --qt-archive or --libraries-src to repair it.")
endif()

include(cmake/CohavoraQtDependencies.cmake)
cohavora_configure_qt_dependencies(
    QT_ROOT "${QT_PATH}"
    LIBRARIES_ROOT "${TDESKTOP_LIBS_DIR}")

# Add UI support libraries and generated resources.
add_subdirectory(src/ui)
cohavora_define_desktop_ui_runtime()

include(cmake/CohavoraMeetingTargets.cmake)

add_subdirectory(src/render)

include(cmake/CohavoraMeetingUiTargets.cmake)

if(COHAVORA_BUILD_MEETING_APP)
    add_subdirectory(src/app)
endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(DEFINED ENV{QT_ROOT} AND NOT "$ENV{QT_ROOT}" STREQUAL "")
        set(cohavora_linux_qt_default "$ENV{QT_ROOT}")
    else()
        set(cohavora_linux_qt_default "${DEPS_DIR}/Libraries/linux64")
    endif()
    if(NOT DEFINED QT_ROOT OR QT_ROOT STREQUAL "")
        set(QT_ROOT "${cohavora_linux_qt_default}" CACHE PATH
            "Linux Qt 6.11.0 (or legacy Qt 5.15.18) static installation root" FORCE)
    endif()
    unset(cohavora_linux_qt_default)
    if(NOT EXISTS "${QT_ROOT}/lib/cmake/Qt5/Qt5Config.cmake"
            AND NOT EXISTS "${QT_ROOT}/lib/cmake/Qt6/Qt6Config.cmake")
        message(FATAL_ERROR
            "A Linux Qt 5.15.18 or Qt 6.11.0 installation is required at '${QT_ROOT}'; "
            "run python3 build/prepare/prepare.py or set QT_ROOT to an existing install root")
    endif()
    set(QT_PATH "${QT_ROOT}")
    include(cmake/CohavoraQtDependencies.cmake)
    cohavora_configure_qt_dependencies(QT_ROOT "${QT_ROOT}")
    if(COHAVORA_LINUX_PRODUCT_UI AND EXISTS "${QT_ROOT}/lib/libqtlibjpeg.a")
        include(cmake/CohavoraLinuxJpeg.cmake)
        cohavora_isolate_linux_jpeg()
    endif()
    add_subdirectory(src/ui)
    if(COHAVORA_LINUX_PRODUCT_UI)
        cohavora_define_desktop_ui_runtime()
        include(cmake/CohavoraMeetingTargets.cmake)
    endif()
    add_subdirectory(src/render)
    if(COHAVORA_LINUX_PRODUCT_UI)
        include(cmake/CohavoraMeetingUiTargets.cmake)
    endif()
    add_subdirectory(src/app)
elseif(APPLE)
    message(FATAL_ERROR
        "Qt desktop meeting app is not supported on Apple platforms. "
        "Use native Swift client with COHAVORA_BUILD_KERNEL_ONLY=ON "
        "(preset 'kernel-macos-arm64-relwithdebinfo' or 'kernel-ios-arm64').")
elseif(COHAVORA_IS_OHOS)
    message(FATAL_ERROR
        "Qt desktop meeting app is not supported on HarmonyOS (OHOS). "
        "Use native ArkUI client with COHAVORA_BUILD_KERNEL_ONLY=ON "
        "(preset 'kernel-ohos-arm64' or 'kernel-ohos-x86_64').")
endif()
endif()

if(TARGET cohavora_ui_theme AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/web/theme_designer/SyncTheme.cmake")
    include(web/theme_designer/SyncTheme.cmake)
    cohavora_sync_web_theme(cohavora_ui_theme)
endif()

# Static Qt plugin imports belong to the executable. OBJECT libraries otherwise
# inject default plugin references while the app links a smaller explicit set.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_PRODUCT_UI AND COHAVORA_BUILD_MEETING_APP AND COHAVORA_QT_NS STREQUAL "Qt5")
    set(cohavora_qt_plugin_types)
    foreach(qt_module IN ITEMS Qt5::Gui Qt5::Network Qt5::WaylandClient)
        get_target_property(module_plugin_types ${qt_module} INTERFACE_QT_PLUGIN_TYPES)
        if(module_plugin_types)
            list(APPEND cohavora_qt_plugin_types ${module_plugin_types})
        endif()
    endforeach()
    list(REMOVE_DUPLICATES cohavora_qt_plugin_types)
    function(cohavora_executable_owns_qt_plugins directory)
        get_property(library_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(library_target IN LISTS library_targets)
            get_target_property(library_type ${library_target} TYPE)
            if(library_type STREQUAL "STATIC_LIBRARY" OR library_type STREQUAL "OBJECT_LIBRARY")
                qt5_import_plugins(${library_target} EXCLUDE_BY_TYPE ${cohavora_qt_plugin_types})
            endif()
        endforeach()
        get_property(child_directories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
        foreach(child_directory IN LISTS child_directories)
            cohavora_executable_owns_qt_plugins("${child_directory}")
        endforeach()
    endfunction()
    cohavora_executable_owns_qt_plugins("${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(TARGET cohavora_app)
    target_link_libraries(cohavora_app PRIVATE cohavora_mimalloc_runtime)
    include(cmake/CohavoraPackaging.cmake)
    if(CMAKE_GENERATOR MATCHES "^Visual Studio")
        set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY
            VS_STARTUP_PROJECT cohavora_app)
    endif()
endif()

# AUTOMOC aggregation sources must remain compiled, but they are generated
# implementation details and should not clutter Visual Studio projects.
if(CMAKE_GENERATOR MATCHES "^Visual Studio")
    function(cohavora_hide_automoc_sources source_dir)
        get_property(directory_targets DIRECTORY "${source_dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(target IN LISTS directory_targets)
            get_target_property(target_automoc ${target} AUTOMOC)
            if(target_automoc)
                get_target_property(target_binary_dir ${target} BINARY_DIR)
                foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
                    set_source_files_properties(
                        "${target_binary_dir}/${target}_autogen/mocs_compilation_${config}.cpp"
                        TARGET_DIRECTORY ${target}
                        PROPERTIES VS_SETTINGS "Visible=false")
                endforeach()
            endif()
        endforeach()

        get_property(subdirectories DIRECTORY "${source_dir}" PROPERTY SUBDIRECTORIES)
        foreach(subdirectory IN LISTS subdirectories)
            cohavora_hide_automoc_sources("${subdirectory}")
        endforeach()
    endfunction()

    cohavora_hide_automoc_sources("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
