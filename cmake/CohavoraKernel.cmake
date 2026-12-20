# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

set(COHAVORA_KERNEL_RTC_SOURCES
    src/kernel/kernel_runtime.cpp
    src/signal/credential_url.cpp
    src/signal/websocket_client.cpp
    src/signal/region_provider.cpp
    src/signal/token_source.cpp
    src/signal/signal_stream.cpp
    src/signal/signal_client.cpp
    src/core/participant.cpp
    src/core/room.cpp
    src/core/room_publish_negotiation.cpp
    src/core/room_remote_subscription.cpp
    src/core/room_data_rpc.cpp
    src/core/room_pipeline_latency.cpp
    src/core/room_data_track.cpp
    src/core/local_audio_track.cpp
    src/core/local_video_track.cpp
    src/core/remote_track_publication.cpp
    src/core/publication_catalog.cpp
    src/core/video_demand_policy.cpp
    src/core/data_stream_assembler.cpp
    src/core/data_stream.cpp
    src/core/data_track/dtp_packet.cpp
    src/core/data_track.cpp
    src/core/whiteboard/whiteboard_session_controller.cpp
    src/core/danmaku/danmaku_session_controller.cpp
    src/core/poll/poll_session_controller.cpp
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
    src/rtc/packet_trailer.cpp
    src/rtc/encoded_video_source.cpp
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
    src/render/native_video_frame_contract.cpp
    src/media/audio_vad.cpp
    src/media/audio_apm.cpp
    src/media/uplink_noise_suppressor.cpp
    src/e2ee/key_provider.cpp
    src/e2ee/invite_key_confirmation.cpp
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
    list(APPEND COHAVORA_KERNEL_RTC_SOURCES
        src/rtc/audio_filter_plugin_win.cpp
        src/platform/win/openssl_thread_cleanup.cpp)
else()
    list(APPEND COHAVORA_KERNEL_RTC_SOURCES
        src/rtc/audio_filter_plugin_posix.cpp)
endif()

set(COHAVORA_KERNEL_RTC_HEADERS
    src/kernel/kernel_runtime.h
    src/media/audio_apm.h
    src/media/uplink_noise_suppressor.h
    src/signal/credential_url.h
    src/signal/websocket_client.h
    src/signal/region_provider.h
    src/signal/token_source.h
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
    src/core/remote_media_plan_builder.h
    src/core/video_demand_policy.h
    src/core/video_demand_types.h
    src/core/data_stream_assembler.h
    src/core/data_track/dtp_packet.h
    src/core/data_track.h
    src/core/whiteboard/whiteboard_transport.h
    src/core/whiteboard/whiteboard_session_controller.h
    src/core/danmaku/danmaku_session_controller.h
    src/core/poll/poll_session_controller.h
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
    src/rtc/packet_trailer.h
    src/rtc/encoded_video_source.h
    src/rtc/rtc_audio_source.h
    src/rtc/rtc_video_source.h
    src/render/owned_i420_frame.h
    src/render/retained_video_frame.h
    src/render/latest_video_frame_core.h
    src/render/latest_video_frame_worker.h
    src/render/video_render_router.h
    src/render/api/render_native_frame_contract.h
    src/render/native_video_frame_contract.h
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

set(COHAVORA_DESKTOP_MEDIA_SOURCES
    src/media/desktop_media_providers.cpp
    src/media/desktop_media_providers.h
)
set(COHAVORA_DESKTOP_MEDIA_HEADERS
    src/media/desktop_media_providers.h
)

if(WIN32)
    list(APPEND COHAVORA_DESKTOP_MEDIA_SOURCES
        src/core/screen_share_session.cpp
        src/rtc/win/d3d11va_video_decoder.h
        src/rtc/win/d3d11va_video_decoder.cpp
        src/render/native_screen_preview_win.cpp
        src/media/media_converters.cpp
        src/media/wasapi_enumerator.cpp
        src/media/wasapi_capture.cpp
        src/media/dshow_enumerator.cpp
        src/media/dshow_capture.cpp
        src/media/mf_camera_capture_win.h
        src/media/mf_camera_capture_win.cpp
        src/media/desktop_capture.cpp
        src/media/d3d11_nv12_frame_buffer.cpp
        src/media/d3d11_nv12_frame_buffer.h
        src/media/wgc_window_capture.cpp
        src/media/camera_source_manager.cpp
        src/media/camera_enumerator.cpp
        src/media/audio_device_enumerator.cpp
        src/media/win/system_audio_capture_win.cpp)
    list(APPEND COHAVORA_DESKTOP_MEDIA_HEADERS
        src/media/system_audio_capture.h
        src/media/media_converters.h
        src/media/wasapi_types.h
        src/media/wasapi_enumerator.h
        src/media/wasapi_capture.h
        src/media/dshow_types.h
        src/media/dshow_enumerator.h
        src/media/dshow_capture.h)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_PRODUCT_UI)
    list(APPEND COHAVORA_DESKTOP_MEDIA_SOURCES
        src/core/screen_share_session.cpp
        src/media/camera_source_manager.cpp
        src/media/camera_enumerator.cpp
        src/media/audio_device_enumerator.cpp
        src/media/linux_camera_capture.cpp
        src/media/linux_camera_capturer.cpp
        src/media/linux_microphone_capture.cpp
        src/media/linux_desktop_capture.cpp
        src/media/linux/wayland_screencast.cpp
        src/media/linux/x11_capture.cpp
        src/media/linux/pipewire_capture.cpp
        src/media/linux/system_audio_capture.cpp)
endif()

if(WIN32 AND NOT COHAVORA_BUILD_KERNEL_ONLY)
    # Process Loopback headers (audioclientactivationparams.h) require
    # NTDDI_VERSION >= NTDDI_WIN10_FE (0x0A00000A); runtime OS build detection
    # guards older Windows releases cleanly without affecting other TUs.
    set_source_files_properties(src/media/win/system_audio_capture_win.cpp PROPERTIES
        COMPILE_DEFINITIONS "NTDDI_VERSION=0x0A00000A")
endif()

if(MSVC)
    # Room's coroutine-heavy state machine exceeds the default COFF section
    # count once the subscription owner protocol is included.
    set_source_files_properties(src/core/room.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
    if(NOT COHAVORA_BUILD_KERNEL_ONLY)
        # The bundled Windows WebRTC includes WGC. This macro changes the layout
        # of DesktopCaptureOptions and must match its compiled library ABI.
        set_source_files_properties(src/media/desktop_capture.cpp PROPERTIES
            COMPILE_DEFINITIONS "RTC_ENABLE_WIN_WGC")
    endif()
endif()

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Source Files"
    FILES ${COHAVORA_KERNEL_RTC_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Header Files"
    FILES ${COHAVORA_KERNEL_RTC_HEADERS})
source_group(TREE "${GEN_DIR}" PREFIX "Generated Files\\Protobuf"
    FILES ${PROTO_SRCS} ${PROTO_HDRS})

add_library(cohavora_kernel_rtc STATIC
    ${PROTO_SRCS}
    ${PROTO_HDRS}
    ${COHAVORA_KERNEL_RTC_SOURCES}
    ${COHAVORA_KERNEL_RTC_HEADERS}
)
set_target_properties(cohavora_kernel_rtc PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)

if(TARGET protobuf::libprotobuf-lite)
    set(COHAVORA_PROTOBUF_TARGET protobuf::libprotobuf-lite)
else()
    set(COHAVORA_PROTOBUF_TARGET protobuf::libprotobuf)
endif()

target_link_libraries(cohavora_kernel_rtc PUBLIC
    cohavora_media_diagnostics
    cohavora_whiteboard_model
    cohavora_business_core
    cohavora_plugins
    cohavora_mimalloc_runtime
    cohavora_fast_json
    asio::asio
    OpenSSL::SSL
    OpenSSL::Crypto
    ${COHAVORA_PROTOBUF_TARGET}
    spdlog::spdlog
    ZLIB::ZLIB
    nlohmann_json::nlohmann_json)

target_include_directories(cohavora_kernel_rtc BEFORE PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    ${CMAKE_CURRENT_SOURCE_DIR}/src/signal
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rtc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/media
    ${CMAKE_CURRENT_SOURCE_DIR}/src/e2ee
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rpc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/telemetry
    ${GEN_DIR}
)
target_include_directories(cohavora_kernel_rtc SYSTEM BEFORE PUBLIC
    ${WEBRTC_ROOT}/include
    ${WEBRTC_ROOT}/include/third_party/libyuv/include
)

if(WIN32)
    if(MSVC)
        # Pull the static-OpenSSL DLL_THREAD_DETACH PE TLS callback into every
        # Windows executable linking cohavora_kernel_rtc so short-lived worker
        # threads release their OpenSSL 3 thread-local DRBG and sparse state.
        target_link_options(cohavora_kernel_rtc INTERFACE
            "/INCLUDE:_tls_used"
            "/INCLUDE:cohavora_openssl_tls_callback")
    endif()
    set_property(SOURCE
        src/telemetry/crash_evidence_provider.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS
        "COHAVORA_ENABLE_MINIDUMP=$<IF:$<CONFIG:Debug,RelWithDebInfo>,1,0>")
    target_link_libraries(cohavora_kernel_rtc PRIVATE
        "$<$<CONFIG:Debug,RelWithDebInfo>:dbghelp>")
    target_link_libraries(cohavora_kernel_rtc PUBLIC
        ws2_32
        winmm
        secur32
        crypt32
        advapi32
        iphlpapi
        dmoguids
        msdmo
        wmcodecdspuuid
        avrt
        ole32
        oleaut32
        propsys
    )
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    target_link_libraries(cohavora_kernel_rtc PRIVATE ${CMAKE_DL_LIBS})
endif()

add_library(cohavora_kernel INTERFACE)
target_link_libraries(cohavora_kernel INTERFACE
    cohavora_kernel_rtc
    cohavora_whiteboard_model)

add_library(cohavora_core INTERFACE)

if(NOT COHAVORA_BUILD_KERNEL_ONLY)
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Source Files"
        FILES ${COHAVORA_DESKTOP_MEDIA_SOURCES})
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Header Files"
        FILES ${COHAVORA_DESKTOP_MEDIA_HEADERS})
    add_library(cohavora_desktop_media STATIC
        ${COHAVORA_DESKTOP_MEDIA_SOURCES}
        ${COHAVORA_DESKTOP_MEDIA_HEADERS}
    )
    set_target_properties(cohavora_desktop_media PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    target_link_libraries(cohavora_desktop_media PUBLIC cohavora_kernel_rtc)
    if(WIN32)
        target_link_libraries(cohavora_desktop_media PUBLIC
            d3d11
            dxgi
            dwmapi
            shcore
            shell32
            strmiids
            amstrmid
            mf
            mfplat
            mfreadwrite
            mfuuid
        )
    endif()
    target_link_libraries(cohavora_core INTERFACE
        cohavora_desktop_media
        cohavora_kernel)
else()
    target_link_libraries(cohavora_core INTERFACE
        cohavora_kernel)
endif()
