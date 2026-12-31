# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# Pure C++ session startup & reconnect lifecycle rules shared by desktop and
# mobile hosts; zero Qt, JNI, WebRTC, or ASIO dependencies.
add_library(cohavora_business_core STATIC
    ${PROJECT_SOURCE_DIR}/src/core/account_scope.cpp
    ${PROJECT_SOURCE_DIR}/src/core/inbound_text_deduplicator.h
    ${PROJECT_SOURCE_DIR}/src/core/auth/biometric_auth_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/auth/biometric_auth_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/danmaku/danmaku_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/danmaku/danmaku_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/danmaku/danmaku_runtime.h
    ${PROJECT_SOURCE_DIR}/src/core/danmaku/danmaku_runtime.cpp
    ${PROJECT_SOURCE_DIR}/src/core/poll/poll_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/poll/poll_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/poll/poll_runtime.h
    ${PROJECT_SOURCE_DIR}/src/core/poll/poll_runtime.cpp
    ${PROJECT_SOURCE_DIR}/src/core/call_invite_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/call_invite_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/chat_attachment_core.h
    ${PROJECT_SOURCE_DIR}/src/core/chat_attachment_core.cpp
    ${PROJECT_SOURCE_DIR}/src/core/local_meeting_recorder.h
    ${PROJECT_SOURCE_DIR}/src/core/local_meeting_recorder.cpp
    ${PROJECT_SOURCE_DIR}/src/core/meeting_catalog_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/meeting_catalog_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/meeting_media_intent.h
    ${PROJECT_SOURCE_DIR}/src/core/meeting_media_intent.cpp
    ${PROJECT_SOURCE_DIR}/src/core/meeting_startup_transaction.h
    ${PROJECT_SOURCE_DIR}/src/core/meeting_session_lifecycle.h
    ${PROJECT_SOURCE_DIR}/src/core/meeting_session_lifecycle.cpp
    ${PROJECT_SOURCE_DIR}/src/core/remote_control/remote_control.cpp
    ${PROJECT_SOURCE_DIR}/src/core/remote_control/usb_hid_keymap.h
    ${PROJECT_SOURCE_DIR}/src/core/remote_control/usb_hid_keymap.cpp
    ${PROJECT_SOURCE_DIR}/src/core/presence_watch_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/presence_watch_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/speech/offline_asr_engine.h
    ${PROJECT_SOURCE_DIR}/src/core/speech/offline_asr_engine.cpp
    ${PROJECT_SOURCE_DIR}/src/core/security/safe_log_redactor.h
    ${PROJECT_SOURCE_DIR}/src/core/security/safe_log_redactor.cpp
    ${PROJECT_SOURCE_DIR}/src/core/annotation/annotation_packet_codec.h
    ${PROJECT_SOURCE_DIR}/src/core/annotation/annotation_packet_codec.cpp
    ${PROJECT_SOURCE_DIR}/src/core/moderation/meeting_moderation_codec.h
    ${PROJECT_SOURCE_DIR}/src/core/moderation/meeting_moderation_codec.cpp
    ${PROJECT_SOURCE_DIR}/src/core/transcript/live_transcript_aggregator.h
    ${PROJECT_SOURCE_DIR}/src/core/transcript/live_transcript_aggregator.cpp
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/service_endpoint_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/service_endpoint_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/openmeeting_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/openmeeting_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/user_event_stream_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/net_protocol/user_event_stream_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/guild/workspace_mode_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/guild/workspace_mode_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/guild/guild_templates.h
    ${PROJECT_SOURCE_DIR}/src/core/guild/guild_templates.cpp
    ${PROJECT_SOURCE_DIR}/src/core/guild/voice_mute_deafen_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/guild/voice_mute_deafen_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/guild/participant_audio_gain.h
    ${PROJECT_SOURCE_DIR}/src/core/guild/participant_audio_gain.cpp
    ${PROJECT_SOURCE_DIR}/src/core/guild/dnd_schedule_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/guild/dnd_schedule_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/openai_stream_parser.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/openai_stream_parser.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/meeting_tool_specs.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/meeting_tool_specs.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/streaming_asr_protocol.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/streaming_asr_protocol.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/ui_grounding_core.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/ui_grounding_core.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/followup_stream_filter.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/followup_stream_filter.cpp
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/followup_engine.h
    ${PROJECT_SOURCE_DIR}/src/core/agent_core/followup_engine.cpp
    ${PROJECT_SOURCE_DIR}/src/core/screen_share/screen_share_adaptation_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/screen_share/screen_share_adaptation_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/screen_share/screen_share_static_frame_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/screen_share/screen_share_static_frame_policy.cpp
    ${PROJECT_SOURCE_DIR}/src/core/update/update_manifest_core.h
    ${PROJECT_SOURCE_DIR}/src/core/update/update_manifest_core.cpp
    ${PROJECT_SOURCE_DIR}/src/core/update/hap_package_verifier.h
    ${PROJECT_SOURCE_DIR}/src/core/update/hap_package_verifier.cpp
    ${PROJECT_SOURCE_DIR}/src/core/video_send_layer_controller.h
    ${PROJECT_SOURCE_DIR}/src/core/video_send_layer_controller.cpp)
target_include_directories(cohavora_business_core PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_business_core PRIVATE
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    cohavora_fast_json
    cohavora_mimalloc_runtime
    ZLIB::ZLIB)
if(WIN32)
    target_link_libraries(cohavora_business_core PRIVATE crypt32 ws2_32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(cohavora_business_core PRIVATE
        Threads::Threads
        ${CMAKE_DL_LIBS})
    if(COHAVORA_IS_OHOS)
        find_library(COHAVORA_OHOS_QOS_LIB qos REQUIRED)
        target_link_libraries(cohavora_business_core PRIVATE "${COHAVORA_OHOS_QOS_LIB}")
    endif()
endif()
set_target_properties(cohavora_business_core PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "meeting")
if(MSVC)
    target_compile_options(cohavora_business_core PRIVATE /utf-8)
endif()
if(COHAVORA_BUILD_MEETING_APP
        AND CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR
        AND NOT COHAVORA_BUILD_JNI
        AND NOT COHAVORA_ENABLE_AUTOMATION_WS
        AND NOT COHAVORA_ENABLE_DEBUG_OPTIONS)
    target_compile_definitions(cohavora_business_core PRIVATE
        "$<$<CONFIG:Release>:COHAVORA_UI_GROUNDING_ENABLE_DESKTOP=1;COHAVORA_UI_GROUNDING_ENABLE_ANDROID=0;COHAVORA_UI_GROUNDING_ENABLE_HARMONY=0>")
endif()
cohavora_optimize_target_for_size(cohavora_business_core)
