cmake_minimum_required(VERSION 3.25)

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

# A vcpkg manifest is activated only when its toolchain is loaded before the
# first project() call. Keep explicit toolchains authoritative, and make the
# documented bare configure command work when VCPKG_ROOT is available.
if(CMAKE_HOST_WIN32)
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
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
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

project(Cohavora VERSION 0.0.1
    DESCRIPTION "Cohavora - Open-source Audio and Video Meeting Client"
    LANGUAGES C CXX)
set(COHAVORA_DISPLAY_NAME "Cohavora · 开源音视频会议客户端")

if(CMAKE_HOST_WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR
            "The selected compiler is not targeting the required 64-bit ABI.")
    endif()
endif()
if(CMAKE_HOST_WIN32)
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID
            AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|X64|AMD64)$")
        message(FATAL_ERROR
            "Compiler architecture '${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}' "
            "does not match the x64 WebRTC and Qt dependency set.")
    endif()
endif()

function(cohavora_compat_option current legacy description default_value)
    if(DEFINED CACHE{${current}})
        set(initial_value "${${current}}")
    elseif(DEFINED CACHE{${legacy}})
        set(initial_value "${${legacy}}")
    else()
        set(initial_value "${default_value}")
    endif()
    if(DEFINED CACHE{${legacy}})
        message(DEPRECATION
            "${legacy} is deprecated; use ${current}. ${current} takes precedence when both are set.")
    endif()
    option(${current} "${description}" "${initial_value}")
endfunction()

if(WIN32)
    set(cohavora_samples_default ON)
else()
    set(cohavora_samples_default OFF)
endif()
cohavora_compat_option(COHAVORA_BUILD_SAMPLES LIVEKIT_BUILD_SAMPLES
    "Build standalone sample applications" ${cohavora_samples_default})
cohavora_compat_option(COHAVORA_BUILD_MEETING_APP LIVEKIT_BUILD_MEETING_APP
    "Build the Qt meeting application" ON)

option(COHAVORA_LINUX_PRODUCT_UI "Build the shared product UI on Linux" OFF)
option(COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED "Enable Linux shared audio after SDK multi-track isolation validation" OFF)
option(COHAVORA_LINUX_HW_ENCODERS "Enable reviewed Linux hardware encoder backends" OFF)
option(COHAVORA_ENABLE_LIBSOXR "Use optional libsoxr backend for AudioResampler when installed" OFF)
if(COHAVORA_LINUX_HW_ENCODERS AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "COHAVORA_LINUX_HW_ENCODERS requires a Linux target")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(cmake/CohavoraAbi.cmake)
include(cmake/CohavoraCompilerConfig.cmake)
include(cmake/CohavoraMediaDiagnostics.cmake)

# Find Packages via CMake / Vcpkg
find_package(asio CONFIG REQUIRED)
find_package(Protobuf REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(WebP CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_compile_definitions(ASIO_STANDALONE)
if(WIN32)
    add_compile_definitions(
        WIN32 _WINDOWS WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
        NOMINMAX _WINSOCK_DEPRECATED_NO_WARNINGS CRL_USE_WINAPI)
endif()

# Protobuf Generation Setup
set(PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/protos)
set(PROTO_FILES
    ${PROTO_DIR}/logger/options.proto
    ${PROTO_DIR}/livekit_metrics.proto
    ${PROTO_DIR}/livekit_models.proto
    ${PROTO_DIR}/livekit_rtc.proto
    ${PROTO_DIR}/openmeeting_meeting.proto
)

set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN_DIR})

# Get protoc executable
if(TARGET protobuf::protoc)
    set(PROTOC_EXE "$<TARGET_FILE:protobuf::protoc>")
    set(PROTOC_DEPENDENCY protobuf::protoc)
else()
    find_program(PROTOC_EXE NAMES protoc REQUIRED)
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
foreach(PROTOBUF_IMPORT_DIR IN LISTS PROTOBUF_IMPORT_DIRS)
    list(APPEND PROTOC_IMPORT_ARGUMENTS "--proto_path=${PROTOBUF_IMPORT_DIR}")
endforeach()

# Custom command to generate protobuf sources
set(PROTO_SRCS
    ${GEN_DIR}/logger/options.pb.cc
    ${GEN_DIR}/livekit_metrics.pb.cc
    ${GEN_DIR}/livekit_models.pb.cc
    ${GEN_DIR}/livekit_rtc.pb.cc
    ${GEN_DIR}/openmeeting_meeting.pb.cc
)
set(PROTO_HDRS
    ${GEN_DIR}/logger/options.pb.h
    ${GEN_DIR}/livekit_metrics.pb.h
    ${GEN_DIR}/livekit_models.pb.h
    ${GEN_DIR}/livekit_rtc.pb.h
    ${GEN_DIR}/openmeeting_meeting.pb.h
)

add_custom_command(
    OUTPUT ${PROTO_SRCS} ${PROTO_HDRS}
    COMMAND ${PROTOC_EXE}
        --proto_path=${PROTO_DIR}
        ${PROTOC_IMPORT_ARGUMENTS}
        --cpp_out=${GEN_DIR}
        ${PROTO_FILES}
    DEPENDS ${PROTO_FILES} ${PROTOBUF_IMPORT_FILES} ${PROTOC_DEPENDENCY}
    COMMENT "Generating C++ Protobuf files from options, metrics, models, and rtc schemas"
    VERBATIM
)

# 源文件列表
set(LIVEKIT_SOURCES
    src/signal/credential_url.cpp
    src/signal/websocket_client.cpp
    src/signal/region_provider.cpp
    src/signal/signal_stream.cpp
    src/signal/signal_client.cpp
    src/core/participant.cpp
    src/core/room.cpp
    src/core/room_publish_negotiation.cpp
    src/core/room_remote_subscription.cpp
    src/core/room_data_rpc.cpp
    src/core/room_data_track.cpp
    src/core/local_audio_track.cpp
    src/core/local_video_track.cpp
    src/core/screen_share_session.cpp
    src/core/remote_track_publication.cpp
    src/core/publication_catalog.cpp
    src/core/video_demand_policy.cpp
    src/core/data_stream_assembler.cpp
    src/core/data_stream.cpp
    src/core/data_track/dtp_packet.cpp
    src/core/data_track.cpp
    src/rtc/webrtc_manager.cpp
    src/rtc/retained_vp8_decoder.cpp
    src/rtc/retained_vp8_decoder.h
    src/rtc/audio_frame.cpp
    src/rtc/video_frame.cpp
    src/rtc/audio_resampler.cpp
    src/rtc/audio_filter_plugin.cpp
    src/rtc/audio_source.cpp
    src/rtc/video_source.cpp
    src/rtc/audio_stream.cpp
    src/rtc/video_stream.cpp
    src/rtc/rtc_audio_source.cpp
    src/rtc/rtc_video_source.cpp
    src/render/owned_i420_frame.cpp
    src/render/retained_video_frame.cpp
    src/render/latest_video_frame_core.cpp
    src/render/latest_video_frame_worker.cpp
    src/render/remote_video_frame_pipeline.cpp
    src/render/remote_video_frame_pipeline.h
    src/render/video_render_frame.h
    src/render/video_render_frame.cpp
    src/render/video_render_router.cpp
    src/media/media_converters.cpp
    src/media/wasapi_enumerator.cpp
    src/media/wasapi_capture.cpp
    src/media/dshow_enumerator.cpp
    src/media/dshow_capture.cpp
    src/media/desktop_capture.cpp
    src/media/d3d11_nv12_frame_buffer.cpp
    src/media/d3d11_nv12_frame_buffer.h
    src/media/wgc_window_capture.cpp
    src/media/camera_source_manager.cpp
    src/media/audio_vad.cpp
    src/media/audio_apm.cpp
    src/media/uplink_noise_suppressor.cpp
    src/e2ee/key_provider.cpp
    src/e2ee/frame_cryptor.cpp
    src/telemetry/crash_handler.cpp
    src/telemetry/crash_evidence_provider.cpp
    src/telemetry/build_identity.cpp
    src/platform/system_hardware_info.cpp
    src/telemetry/diagnostic_event.cpp
    src/telemetry/diagnostic_file_sink.cpp
    src/telemetry/diagnostic_pipeline.cpp
    src/telemetry/diagnostic_bundle.cpp
    src/telemetry/diagnostic_spdlog_bridge.cpp
    src/telemetry/e2e_media_marker.cpp
    src/telemetry/e2e_measurement.cpp
    src/telemetry/log_redaction.cpp
    src/telemetry/process_resource_sampler.cpp
    src/telemetry/stability_ledger.cpp
    src/telemetry/stats_collector.cpp
    src/telemetry/session_telemetry.cpp
    src/telemetry/telemetry_checkpoint.cpp
    src/telemetry/telemetry_operation_timeline.cpp
    src/telemetry/telemetry_report.cpp
)

if(WIN32)
    list(APPEND LIVEKIT_SOURCES
        src/rtc/audio_filter_plugin_win.cpp
        src/render/native_screen_preview_win.cpp)
else()
    list(APPEND LIVEKIT_SOURCES src/rtc/audio_filter_plugin_posix.cpp)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(REMOVE_ITEM LIVEKIT_SOURCES
        src/core/screen_share_session.cpp
        src/media/media_converters.cpp
        src/media/wasapi_enumerator.cpp
        src/media/wasapi_capture.cpp
        src/media/dshow_enumerator.cpp
        src/media/dshow_capture.cpp
        src/media/desktop_capture.cpp
        src/media/d3d11_nv12_frame_buffer.cpp
        src/media/d3d11_nv12_frame_buffer.h
        src/media/wgc_window_capture.cpp
        src/media/camera_source_manager.cpp)
    if(COHAVORA_LINUX_PRODUCT_UI)
        list(APPEND LIVEKIT_SOURCES
            src/core/screen_share_session.cpp
            src/media/camera_source_manager.cpp
            src/media/linux_camera_capture.cpp
            src/media/linux_camera_capturer.cpp
            src/media/linux_microphone_capture.cpp
            src/media/linux_desktop_capture.cpp
            src/media/linux/wayland_screencast.cpp
            src/media/linux/pipewire_capture.cpp
            src/media/linux/system_audio_capture.cpp)
    endif()
endif()
if(WIN32 OR COHAVORA_LINUX_PRODUCT_UI)
    list(APPEND LIVEKIT_SOURCES
        src/media/camera_enumerator.cpp
        src/media/audio_device_enumerator.cpp)
endif()

if(MSVC)
    # Room's coroutine-heavy state machine exceeds the default COFF section
    # count once the subscription owner protocol is included.
    set_source_files_properties(src/core/room.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
    # The bundled Windows WebRTC includes WGC. This macro changes the layout
    # of DesktopCaptureOptions and must match its compiled library ABI.
    set_source_files_properties(src/media/desktop_capture.cpp PROPERTIES
        COMPILE_DEFINITIONS "RTC_ENABLE_WIN_WGC")
endif()

# 头文件列表
set(LIVEKIT_HEADERS
    src/media/audio_apm.h
    src/media/uplink_noise_suppressor.h
    src/signal/credential_url.h
    src/signal/websocket_client.h
    src/signal/region_provider.h
    src/signal/signal_stream.h
    src/signal/signal_client.h
    src/core/room.h
    src/core/detail/room_internal.h
    src/core/operation.h
    src/core/participant.h
    src/core/track.h
    src/core/local_audio_track.h
    src/core/local_video_track.h
    src/core/remote_track_publication.h
    src/core/publication_catalog.h
    src/core/video_demand_policy.h
    src/core/video_demand_types.h
    src/core/data_stream_assembler.h
    src/core/data_track/dtp_packet.h
    src/core/data_track.h
    src/rtc/webrtc_manager.h
    src/rtc/audio_frame.h
    src/rtc/video_frame.h
    src/rtc/audio_resampler.h
    src/rtc/audio_filter_plugin.h
    src/rtc/audio_filter_plugin_internal.h
    src/rtc/audio_source.h
    src/rtc/video_source.h
    src/rtc/audio_stream.h
    src/rtc/video_stream.h
    src/rtc/rtc_audio_source.h
    src/rtc/rtc_video_source.h
    src/render/owned_i420_frame.h
    src/render/retained_video_frame.h
    src/render/latest_video_frame_core.h
    src/render/latest_video_frame_worker.h
    src/render/video_render_router.h
    src/media/media_converters.h
    src/media/wasapi_types.h
    src/media/wasapi_enumerator.h
    src/media/wasapi_capture.h
    src/media/dshow_types.h
    src/media/dshow_enumerator.h
    src/media/dshow_capture.h
    src/media/audio_vad.h
    src/e2ee/key_provider.h
    src/e2ee/frame_cryptor.h
    src/rpc/rpc_types.h
    src/rpc/chat_message.h
    src/telemetry/stats.h
    src/telemetry/stats_collector.h
    src/telemetry/session_telemetry.h
    src/telemetry/telemetry.h
    src/telemetry/crash_handler.h
    src/telemetry/crash_evidence_provider.h
    src/telemetry/build_identity.h
    src/platform/system_hardware_info.h
    src/platform/openssl_thread_cleanup.h
    src/telemetry/bounded_callback.h
    src/telemetry/diagnostic_event.h
    src/telemetry/diagnostic_file_sink.h
    src/telemetry/diagnostic_pipeline.h
    src/telemetry/diagnostic_bundle.h
    src/telemetry/diagnostic_spdlog_bridge.h
    src/telemetry/e2e_media_marker.h
    src/telemetry/e2e_measurement.h
    src/telemetry/log_redaction.h
    src/telemetry/process_resource_sampler.h
    src/telemetry/stability_ledger.h
    src/telemetry/telemetry_checkpoint.h
    src/telemetry/telemetry_operation_timeline.h
    src/telemetry/telemetry_report.h
    src/telemetry/safe_spawn.h
    src/telemetry/coro_allocator.h
)

# 源文件分组
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Source Files" FILES ${LIVEKIT_SOURCES})

# 头文件分组
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Header Files" FILES ${LIVEKIT_HEADERS})

# Keep generated protobuf sources together in Visual Studio while preserving
# subdirectories such as logger/ beneath the generated output root.
source_group(TREE "${GEN_DIR}" PREFIX "Generated Files\\Protobuf"
    FILES ${PROTO_SRCS} ${PROTO_HDRS})

# source_group is directory-scoped, so Qt target directories call this helper.
# Static plugin imports are supplied transitively through INTERFACE_SOURCES.
function(cohavora_group_qt_generated_sources)
    source_group("Generated Files" REGULAR_EXPRESSION
        [[.*mocs_compilation.*|.*Qt5(Gui|Widgets)_[^/\\]*_Import\.cpp$]])
endfunction()
cohavora_group_qt_generated_sources()

# Main Signaling Library
add_library(cohavora_core STATIC
    ${PROTO_SRCS}
    ${PROTO_HDRS}
    ${LIVEKIT_SOURCES}
    ${LIVEKIT_HEADERS}
)

# Local crash dumps are available only in developer configurations.
target_link_libraries(cohavora_core PUBLIC cohavora_media_diagnostics)

if(WIN32)
    target_sources(cohavora_core PRIVATE
        src/platform/win/openssl_thread_cleanup.cpp)
    if(MSVC)
        # Pull the static-OpenSSL DLL_THREAD_DETACH PE TLS callback into every
        # Windows executable linking cohavora_core so short-lived worker threads
        # release their OpenSSL 3 thread-local DRBG and sparse-array state.
        target_link_options(cohavora_core INTERFACE
            "/INCLUDE:_tls_used"
            "/INCLUDE:cohavora_openssl_tls_callback")
    endif()
    set_property(SOURCE
        src/telemetry/crash_evidence_provider.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS
        "COHAVORA_ENABLE_MINIDUMP=$<IF:$<CONFIG:Debug,RelWithDebInfo>,1,0>")
    target_link_libraries(cohavora_core PRIVATE
        "$<$<CONFIG:Debug,RelWithDebInfo>:dbghelp>")
endif()

# Project Local Dependencies Directory (./deps)
if(NOT DEFINED DEPS_DIR)
    set(DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps")
endif()

# WebRTC Root Directory
if(NOT DEFINED WEBRTC_ROOT)
    if(DEFINED ENV{WEBRTC_ROOT})
        set(WEBRTC_ROOT "$ENV{WEBRTC_ROOT}")
    else()
        set(WEBRTC_ROOT "${DEPS_DIR}/webrtc")
    endif()
endif()

target_include_directories(cohavora_core BEFORE PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/signal
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rtc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/media
    ${CMAKE_CURRENT_SOURCE_DIR}/src/e2ee
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rpc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/telemetry
    ${GEN_DIR}
    ${WEBRTC_ROOT}/include
    ${WEBRTC_ROOT}/include/third_party/libyuv/include
)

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
        "${WEBRTC_ROOT}/include/third_party/boringssl/src/include/openssl/ssl.h")
else()
    list(APPEND WEBRTC_REQUIRED_PATHS
        "${WEBRTC_ROOT}/include/boringssl/openssl/ssl.h")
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
            "ed2603a8f1b150f4445120046884a1671098f8bc20a45e1dbdd75a0f04f30a64")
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
        OR retained_vp8_sdk_hash STREQUAL "c54378891a25c62be43e94ae72356de8436d8f4787c9f469705c24e9e1ce6029")
    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug")
        set_property(SOURCE src/rtc/retained_vp8_decoder.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            "$<$<NOT:$<CONFIG:Debug>>:COHAVORA_CERTIFIED_VP8=1>")
    else()
        set_property(SOURCE src/rtc/retained_vp8_decoder.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            COHAVORA_CERTIFIED_VP8=1)
    endif()
endif()

# The packaged WebRTC archive already prefixes its internal BoringSSL symbols.
# Consumers must keep using the application's OpenSSL headers because public
# ASIO SSL objects cross target boundaries. The prefix kit remains a required
# package artifact for rebuilding WebRTC, but is not a consumer compile option.
add_library(cohavora_webrtc_sdk INTERFACE)
set(COHAVORA_WEBRTC_PACKAGE_PROFILE "" CACHE FILEPATH
    "Reviewed profile for a separately built WebRTC SDK")
include(cmake/CohavoraWebRtcPackage.cmake)
if(WIN32 AND COHAVORA_WEBRTC_HAS_BACKEND_ENCODERS)
    # The default SDK has no external encoder API. Add AMF only after the
    # reviewed codec package and its linked archives have been verified.
    target_sources(cohavora_core PRIVATE
        src/rtc/d3d11_amf_video_encoder.cpp
        src/rtc/d3d11_amf_video_encoder.h)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_HW_ENCODERS)
    target_sources(cohavora_core PRIVATE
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
if(NOT WIN32 AND (COHAVORA_E2EE_BACKEND_PACKAGE_DIR OR COHAVORA_E2EE_PATCH_DIR
        OR COHAVORA_E2EE_MEDIA_GUARD_DIR))
    message(FATAL_ERROR "The native E2EE overlay is validated for Windows WebRTC only")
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
    add_library(cohavora_e2ee_backend_repair OBJECT
        "${COHAVORA_E2EE_PATCH_DIR}/frame_crypto_transformer.cc")
    target_compile_features(cohavora_e2ee_backend_repair PRIVATE cxx_std_20)
    target_compile_definitions(cohavora_e2ee_backend_repair PRIVATE BORINGSSL_PREFIX=cohavora_bssl)
    target_include_directories(cohavora_e2ee_backend_repair BEFORE PRIVATE
        "${COHAVORA_E2EE_PATCH_DIR}/include"
        "${WEBRTC_ROOT}/include/third_party/boringssl/src/include"
        "${WEBRTC_ROOT}/include/third_party/abseil-cpp"
        "$<$<CONFIG:Debug>:${WEBRTC_DEBUG_PREFIX_DIR}>"
        "$<$<NOT:$<CONFIG:Debug>>:${WEBRTC_RELEASE_PREFIX_DIR}>")
    target_link_libraries(cohavora_e2ee_backend_repair PRIVATE cohavora_webrtc_sdk)
    # Link the replacement object directly before archive resolution. Keep its
    # BoringSSL headers/defines private; application ASIO uses OpenSSL.
    # Keep replacements as direct final-link inputs. Placing them inside the
    # core archive lets WebRTC's archive satisfy its own internal references
    # first, silently selecting the original channel implementation.
    target_sources(cohavora_core INTERFACE $<TARGET_OBJECTS:cohavora_e2ee_backend_repair>)
    target_include_directories(cohavora_core BEFORE PUBLIC "${COHAVORA_E2EE_PATCH_DIR}/include")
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
    target_compile_definitions(cohavora_core PRIVATE COHAVORA_E2EE_MEDIA_GUARD=1)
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
    find_library(COHAVORA_GIO_LIBRARY NAMES gio-2.0 libgio-2.0.so.0 REQUIRED)
    find_library(COHAVORA_GOBJECT_LIBRARY NAMES gobject-2.0 libgobject-2.0.so.0 REQUIRED)
    find_library(COHAVORA_GLIB_LIBRARY NAMES glib-2.0 libglib-2.0.so.0 REQUIRED)
    target_link_libraries(cohavora_webrtc_sdk INTERFACE
        Threads::Threads ${CMAKE_DL_LIBS} rt X11::X11
        "${COHAVORA_GIO_LIBRARY}"
        "${COHAVORA_GOBJECT_LIBRARY}"
        "${COHAVORA_GLIB_LIBRARY}")
    if(COHAVORA_LINUX_PRODUCT_UI)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(COHAVORA_SCREENCAST REQUIRED IMPORTED_TARGET
            gio-unix-2.0 "libpipewire-0.3>=1.0" libspa-0.2)
        pkg_check_modules(COHAVORA_PULSE REQUIRED IMPORTED_TARGET libpulse)
        target_link_libraries(cohavora_core PRIVATE PkgConfig::COHAVORA_SCREENCAST)
        target_link_libraries(cohavora_core PRIVATE PkgConfig::COHAVORA_PULSE)
        if(COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED)
            set_property(SOURCE src/media/linux/system_audio_capture.cpp APPEND PROPERTY
                COMPILE_DEFINITIONS COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED=1)
        endif()
    endif()
endif()

target_link_libraries(cohavora_core PRIVATE
    cohavora_webrtc_sdk)
if(COHAVORA_ENABLE_LIBSOXR)
    find_path(SOXR_INCLUDE_DIR NAMES soxr.h)
    find_library(SOXR_LIBRARY NAMES soxr)
    if(SOXR_INCLUDE_DIR AND SOXR_LIBRARY)
        target_include_directories(cohavora_core PRIVATE "${SOXR_INCLUDE_DIR}")
        target_link_libraries(cohavora_core PRIVATE "${SOXR_LIBRARY}")
        target_compile_definitions(cohavora_core PRIVATE COHAVORA_HAS_LIBSOXR=1)
        message(STATUS "[AudioResampler] Optional libsoxr enabled: ${SOXR_LIBRARY}")
    else()
        message(WARNING "COHAVORA_ENABLE_LIBSOXR=ON but libsoxr was not found; falling back to WebRTC SincResampler")
    endif()
endif()
if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(cohavora_core PRIVATE ${CMAKE_DL_LIBS})
endif()
target_link_libraries(cohavora_core PUBLIC
    asio::asio
    OpenSSL::SSL
    OpenSSL::Crypto
    protobuf::libprotobuf
    spdlog::spdlog
    ZLIB::ZLIB
    nlohmann_json::nlohmann_json)
if(WIN32)
target_link_libraries(cohavora_core PUBLIC
    ws2_32
    winmm
    secur32
    crypt32
    advapi32
    iphlpapi
    dmoguids
    msdmo
    amstrmid
    wmcodecdspuuid
    avrt
    strmiids
    ole32
    oleaut32
    propsys
    d3d11
    dxgi
    dwmapi
    shcore
    shell32
)
endif()

if(COHAVORA_BUILD_SAMPLES)
    add_subdirectory(samples)
endif()

if(COHAVORA_BUILD_MEETING_APP)
if(WIN32)
if(NOT DEFINED TDESKTOP_LIBS_DIR)
    if(DEFINED ENV{TDESKTOP_LIBS_DIR})
        set(TDESKTOP_LIBS_DIR "$ENV{TDESKTOP_LIBS_DIR}")
    else()
        set(TDESKTOP_LIBS_DIR "${DEPS_DIR}/Libraries/win64")
    endif()
endif()

set(QT_PATH "${TDESKTOP_LIBS_DIR}/Qt-5.15.18")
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
            "Linux Qt 5.15.18 static installation root" FORCE)
    endif()
    unset(cohavora_linux_qt_default)
    if(NOT EXISTS "${QT_ROOT}/lib/cmake/Qt5/Qt5Config.cmake")
        message(FATAL_ERROR
            "A Linux Qt 5.15.18 installation is required at '${QT_ROOT}'; "
            "run python3 build/prepare/prepare.py or set QT_ROOT to an existing install root")
    endif()
    set(QT_PATH "${QT_ROOT}")
    include(cmake/CohavoraQtDependencies.cmake)
    cohavora_configure_qt_dependencies(QT_ROOT "${QT_ROOT}")
    if(COHAVORA_LINUX_PRODUCT_UI)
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
endif()
endif()

# Static Qt plugin imports belong to the executable. OBJECT libraries otherwise
# inject default plugin references while the app links a smaller explicit set.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_PRODUCT_UI AND COHAVORA_BUILD_MEETING_APP)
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
