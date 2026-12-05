# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# Pure C++ session startup & reconnect lifecycle rules shared by desktop and
# mobile hosts; zero Qt, JNI, WebRTC, or ASIO dependencies.
add_library(cohavora_business_core STATIC
    ${PROJECT_SOURCE_DIR}/src/core/account_scope.cpp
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
    ${PROJECT_SOURCE_DIR}/src/core/presence_watch_policy.h
    ${PROJECT_SOURCE_DIR}/src/core/presence_watch_policy.cpp)
target_include_directories(cohavora_business_core PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_business_core PRIVATE
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(cohavora_business_core PRIVATE crypt32 ws2_32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(cohavora_business_core PRIVATE Threads::Threads)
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
