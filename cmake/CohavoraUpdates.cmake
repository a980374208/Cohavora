# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# Configure these when packaging the client. The signing private key stays with
# the publisher; only the raw Ed25519 public key is embedded in the application.
option(COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN
    "Explicitly allow the fixed Alibaba Cloud HTTP static download origin on Windows" OFF)
set(COHAVORA_UPDATE_PRIMARY_URL
    "https://github.com/a980374208/Cohavora/releases/latest/download/latest.json" CACHE STRING
    "Primary HTTPS URL of the signed stable manifest")
set(COHAVORA_UPDATE_FALLBACK_URL
    "https://github.com/a980374208/Cohavora/releases/latest/download/latest.json"
    CACHE STRING "Public HTTPS URL of the identical signed fallback manifest")
set(COHAVORA_UPDATE_PUBLIC_KEY_HEX
    "20cdd8328dd6f7ddc2842be3897176b2803e9b3b7ebd71da6c8ce4fbaeb13e42" CACHE STRING
    "Trusted raw Ed25519 public key (64 hexadecimal characters)")
set(COHAVORA_UPDATE_TRUSTED_SIGNER_SHA256S "" CACHE STRING
    "Optional semicolon- or comma-separated trusted Authenticode certificate SHA-256 hex digests")
set(_cohavora_default_trusted_publishers "")
if(COHAVORA_UPDATE_PRIMARY_URL AND COHAVORA_UPDATE_PUBLIC_KEY_HEX)
    set(_cohavora_default_trusted_publishers "SignPath Foundation")
endif()
set(COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES "${_cohavora_default_trusted_publishers}" CACHE STRING
    "Optional semicolon- or comma-separated trusted Authenticode publisher Common Names")
unset(_cohavora_default_trusted_publishers)

# Linux never inherits the Windows channel or its trust anchor. Production
# distribution should use a signed APT repository. The optional standalone
# channel only verifies and exports a DEB; it cannot install or elevate.
set(COHAVORA_LINUX_UPDATE_PRIMARY_URL "" CACHE STRING "HTTPS Linux schema-2 manifest; empty disables Linux checks")
set(COHAVORA_LINUX_UPDATE_FALLBACK_URL "" CACHE STRING "Optional HTTPS Linux schema-2 fallback")
set(COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX "" CACHE STRING "Independent trusted Linux Ed25519 public key")
foreach(linux_url IN ITEMS COHAVORA_LINUX_UPDATE_PRIMARY_URL COHAVORA_LINUX_UPDATE_FALLBACK_URL)
    if(${linux_url} AND NOT "${${linux_url}}" MATCHES "^https://")
        message(FATAL_ERROR "${linux_url} must use HTTPS")
    endif()
endforeach()
if(COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX)
    string(LENGTH "${COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX}" linux_key_length)
    if(NOT linux_key_length EQUAL 64 OR NOT COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX MATCHES "^[0-9a-fA-F]+$")
        message(FATAL_ERROR "COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX must contain 64 hex characters")
    endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
        (NOT COHAVORA_LINUX_UPDATE_PRIMARY_URL OR NOT COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX))
    message(STATUS "[Updates] Linux signed source not configured; Linux update checks remain disabled")
endif()

if(COHAVORA_UPDATE_PUBLIC_KEY_HEX)
    string(LENGTH "${COHAVORA_UPDATE_PUBLIC_KEY_HEX}" key_length)
    if(NOT key_length EQUAL 64 OR
            NOT COHAVORA_UPDATE_PUBLIC_KEY_HEX MATCHES "^[0-9a-fA-F]+$")
        message(FATAL_ERROR "COHAVORA_UPDATE_PUBLIC_KEY_HEX must contain 64 hex characters")
    endif()
endif()
if(COHAVORA_UPDATE_PRIMARY_URL AND NOT COHAVORA_UPDATE_PRIMARY_URL MATCHES "^https://")
    if(NOT COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN
            OR NOT COHAVORA_UPDATE_PRIMARY_URL MATCHES
                "^http://123\\.56\\.225\\.164(:80)?/downloads/.+$")
        message(FATAL_ERROR "COHAVORA_UPDATE_PRIMARY_URL must use HTTPS (or enable COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN for the fixed Alibaba Cloud downloads origin)")
    endif()
endif()
if(COHAVORA_UPDATE_FALLBACK_URL AND NOT COHAVORA_UPDATE_FALLBACK_URL MATCHES "^https://")
    message(FATAL_ERROR "COHAVORA_UPDATE_FALLBACK_URL must be an HTTPS URL")
endif()
if(NOT COHAVORA_UPDATE_PRIMARY_URL OR NOT COHAVORA_UPDATE_PUBLIC_KEY_HEX)
    message(STATUS "[Updates] Web manifest URL/public key not configured; update checks remain disabled")
endif()

# Escape user-supplied cache strings before inserting them in C++ literals.
foreach(update_option IN ITEMS
        COHAVORA_UPDATE_PRIMARY_URL COHAVORA_UPDATE_FALLBACK_URL COHAVORA_UPDATE_PUBLIC_KEY_HEX
        COHAVORA_LINUX_UPDATE_PRIMARY_URL COHAVORA_LINUX_UPDATE_FALLBACK_URL COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX)
    set(${update_option}_CPP "${${update_option}}")
    string(REPLACE "\\" "\\\\" ${update_option}_CPP "${${update_option}_CPP}")
    string(REPLACE "\"" "\\\"" ${update_option}_CPP "${${update_option}_CPP}")
    string(REPLACE "\n" "\\n" ${update_option}_CPP "${${update_option}_CPP}")
    string(REPLACE "\r" "\\r" ${update_option}_CPP "${${update_option}_CPP}")
endforeach()
foreach(pin_option IN ITEMS
        COHAVORA_UPDATE_TRUSTED_SIGNER_SHA256S COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES)
    set(${pin_option}_CPP "${${pin_option}}")
    string(REPLACE "\\" "\\\\" ${pin_option}_CPP "${${pin_option}_CPP}")
    string(REPLACE "\"" "\\\"" ${pin_option}_CPP "${${pin_option}_CPP}")
    string(REPLACE "\n" "\\n" ${pin_option}_CPP "${${pin_option}_CPP}")
    string(REPLACE "\r" "\\r" ${pin_option}_CPP "${${pin_option}_CPP}")
endforeach()
if(COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN)
    set(COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN_INT 1)
else()
    set(COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN_INT 0)
endif()
configure_file(${PROJECT_SOURCE_DIR}/src/update/update_config.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/src/update/update_config.h @ONLY)

add_library(cohavora_updates STATIC
    ${PROJECT_SOURCE_DIR}/src/update/update_manifest.cpp
    ${PROJECT_SOURCE_DIR}/src/update/update_manifest.h
    ${PROJECT_SOURCE_DIR}/src/update/update_service.cpp
    ${PROJECT_SOURCE_DIR}/src/update/update_service.h)
target_include_directories(cohavora_updates PUBLIC ${PROJECT_SOURCE_DIR}
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(cohavora_updates PUBLIC cohavora::qt_network_runtime
    PRIVATE OpenSSL::SSL OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(cohavora_updates PRIVATE advapi32 shell32 wintrust crypt32)
endif()
set_target_properties(cohavora_updates PROPERTIES AUTOMOC ON FOLDER "app/updates")
if(MSVC)
    target_compile_options(cohavora_updates PRIVATE /utf-8)
endif()
cohavora_optimize_target_for_size(cohavora_updates)
