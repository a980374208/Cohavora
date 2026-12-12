# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

option(COHAVORA_ENABLE_AUTOMATION_WS
    "Enable loopback-only obs-websocket style automation server"
    OFF)

if(COHAVORA_ENABLE_AUTOMATION_WS)
    # Room, Track and frame owners are shared across several static targets.
    add_compile_definitions(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS=1)
    add_library(cohavora_automation_ws STATIC
        ${PROJECT_SOURCE_DIR}/src/automation/automation_ws_protocol.h
        ${PROJECT_SOURCE_DIR}/src/automation/automation_ws_protocol.cpp
        ${PROJECT_SOURCE_DIR}/src/automation/automation_ws_server.h
        ${PROJECT_SOURCE_DIR}/src/automation/automation_ws_server.cpp
    )
    target_include_directories(cohavora_automation_ws PUBLIC
        "${PROJECT_SOURCE_DIR}"
    )
    target_link_libraries(cohavora_automation_ws PUBLIC
        asio::asio
        nlohmann_json::nlohmann_json
    )
    target_link_libraries(cohavora_automation_ws PRIVATE
        OpenSSL::Crypto
    )
    target_compile_definitions(cohavora_automation_ws PUBLIC
        ASIO_STANDALONE
    )
    if(WIN32)
        target_link_libraries(cohavora_automation_ws PRIVATE crypt32 ws2_32)
        target_compile_definitions(cohavora_automation_ws PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
        )
    else()
        find_package(Threads REQUIRED)
        target_link_libraries(cohavora_automation_ws PRIVATE Threads::Threads)
    endif()
    set_target_properties(cohavora_automation_ws PROPERTIES
        AUTOMOC OFF
        POSITION_INDEPENDENT_CODE ON
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        FOLDER "automation"
    )
    if(MSVC)
        target_compile_options(cohavora_automation_ws PRIVATE /utf-8)
    endif()
endif()
