# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# The default SDK keeps its established integration. An explicitly selected
# reviewed profile binds separately built SDK archives and their static deps.
include_guard(GLOBAL)
# This is a configure-time capability, separate from the C++ definition.
# Reset it before the default-SDK early return on every configure.
set(COHAVORA_WEBRTC_HAS_BACKEND_ENCODERS OFF)
set(COHAVORA_WEBRTC_HAS_X265_ENCODER OFF)
set(COHAVORA_WEBRTC_HAS_LINUX_NVENC OFF)
set(COHAVORA_WEBRTC_HAS_LINUX_QSV OFF)
set(COHAVORA_WEBRTC_HAS_LINUX_VAAPI OFF)
set(COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME "")
set(COHAVORA_WEBRTC_DISABLE_LIBAOM_AV1_ENCODER OFF)
set(cohavora_webrtc_has_x265 OFF)
set(cohavora_webrtc_Debug_has_x265 OFF)
set(cohavora_webrtc_Release_has_x265 OFF)
if(OHOS OR CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    set(cohavora_webrtc_is_ohos ON)
else()
    set(cohavora_webrtc_is_ohos OFF)
endif()
if(WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT APPLE AND NOT ANDROID AND NOT cohavora_webrtc_is_ohos)
    set(cohavora_webrtc_is_windows ON)
else()
    set(cohavora_webrtc_is_windows OFF)
endif()
set(cohavora_effective_webrtc_profile "${COHAVORA_WEBRTC_PACKAGE_PROFILE}")
if(NOT cohavora_effective_webrtc_profile AND NOT CMAKE_SCRIPT_MODE_FILE)
    if(cohavora_webrtc_is_windows
            AND retained_vp8_sdk_hash STREQUAL "86fb139c202b0e6940751a26973c14f2c730efe3e210faa50705d94cf6e68716"
            AND EXISTS "${WEBRTC_ROOT}/lib/Release/vpl.lib"
            AND EXISTS "${WEBRTC_ROOT}/lib/Debug/vpld.lib")
        set(cohavora_effective_webrtc_profile
            "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-package.json")
    elseif(ANDROID
            AND retained_vp8_sdk_hash STREQUAL "47633900dc1c61cf014b832e0d4db43198a1bae8a0afd7c7c7a0b3a40b47b277"
            AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-android-arm64-profile.json")
        set(cohavora_effective_webrtc_profile
            "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-android-arm64-profile.json")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux"
            AND (retained_vp8_sdk_hash STREQUAL "dd1fd38aa911fdf949b309f21e23fd522f7530b791e9b29572f1d66b11a5f601"
                 OR retained_vp8_sdk_hash STREQUAL "ed2603a8f1b150f4445120046884a1671098f8bc20a45e1dbdd75a0f04f30a64")
            AND EXISTS "${WEBRTC_ROOT}/metadata/package.json")
        set(cohavora_effective_webrtc_profile "${WEBRTC_ROOT}/metadata/package.json")
    elseif(cohavora_webrtc_is_ohos
            AND retained_vp8_sdk_hash STREQUAL "8bdd221d4a430714f1f7f3bd30f3521a77ab6072c0272c08840aee6e2e302e28"
            AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-ohos-arm64-profile.json")
        set(cohavora_effective_webrtc_profile
            "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-ohos-arm64-profile.json")
    elseif(cohavora_webrtc_is_ohos
            AND retained_vp8_sdk_hash STREQUAL "f4cb3e17323bd4c3f1464dd1b5a4d07a42817ccf83d9b05fa901555749eaccc6"
            AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-ohos-x86_64-profile.json")
        set(cohavora_effective_webrtc_profile
            "${CMAKE_CURRENT_LIST_DIR}/../build/prepare/webrtc-ohos-x86_64-profile.json")
    endif()
endif()
if(NOT cohavora_effective_webrtc_profile)
    if(COHAVORA_LINUX_HW_ENCODERS)
        message(FATAL_ERROR "Linux hardware encoders require a reviewed WebRTC package profile")
    endif()
    return()
endif()

file(READ "${cohavora_effective_webrtc_profile}" cohavora_webrtc_profile)
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${cohavora_effective_webrtc_profile}")
endif()
string(JSON cohavora_webrtc_schema GET "${cohavora_webrtc_profile}" schema_version)
string(JSON cohavora_webrtc_package_id GET "${cohavora_webrtc_profile}" package_id)
string(JSON cohavora_webrtc_prefix GET "${cohavora_webrtc_profile}" boringssl_prefix)
if(NOT cohavora_webrtc_schema EQUAL 1 OR
   cohavora_webrtc_package_id STREQUAL "" OR
   NOT cohavora_webrtc_prefix STREQUAL "cohavora_bssl")
    message(FATAL_ERROR "Unsupported reviewed WebRTC package profile")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    string(JSON cohavora_webrtc_platform GET "${cohavora_webrtc_profile}" platform)
    if(NOT cohavora_webrtc_platform STREQUAL "linux-x86_64")
        message(FATAL_ERROR "Reviewed WebRTC package does not target Linux x86_64")
    endif()
elseif(APPLE AND IOS)
    string(JSON cohavora_webrtc_platform GET "${cohavora_webrtc_profile}" platform)
    if(CMAKE_OSX_SYSROOT MATCHES "iphonesimulator"
            OR VCPKG_TARGET_TRIPLET MATCHES "simulator")
        set(cohavora_expected_ios_platform "ios-arm64-simulator")
    else()
        set(cohavora_expected_ios_platform "ios-arm64")
    endif()
    if(NOT cohavora_webrtc_platform STREQUAL cohavora_expected_ios_platform)
        message(FATAL_ERROR
            "Reviewed WebRTC package targets '${cohavora_webrtc_platform}', expected '${cohavora_expected_ios_platform}'")
    endif()
elseif(APPLE AND NOT IOS)
    string(JSON cohavora_webrtc_platform GET "${cohavora_webrtc_profile}" platform)
    if(NOT cohavora_webrtc_platform STREQUAL "macos-arm64")
        message(FATAL_ERROR "Reviewed WebRTC package does not target macOS arm64")
    endif()
elseif(ANDROID)
    string(JSON cohavora_webrtc_platform GET "${cohavora_webrtc_profile}" platform)
    if(NOT cohavora_webrtc_platform STREQUAL "android-arm64")
        message(FATAL_ERROR "Reviewed WebRTC package does not target Android arm64")
    endif()
elseif(cohavora_webrtc_is_ohos)
    string(JSON cohavora_webrtc_platform GET "${cohavora_webrtc_profile}" platform)
    if(DEFINED OHOS_ARCH AND NOT OHOS_ARCH STREQUAL "")
        if(OHOS_ARCH STREQUAL "x86_64")
            set(cohavora_expected_ohos_platform "ohos-x86_64")
            set(cohavora_expected_ohos_arch "x86_64")
        elseif(OHOS_ARCH MATCHES "^(arm64-v8a|arm64|aarch64)$")
            set(cohavora_expected_ohos_platform "ohos-arm64")
            set(cohavora_expected_ohos_arch "arm64")
        else()
            message(FATAL_ERROR "Unsupported OHOS_ARCH '${OHOS_ARCH}'")
        endif()
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
        set(cohavora_expected_ohos_platform "ohos-x86_64")
        set(cohavora_expected_ohos_arch "x86_64")
    else()
        set(cohavora_expected_ohos_platform "ohos-arm64")
        set(cohavora_expected_ohos_arch "arm64")
    endif()
    if(NOT cohavora_webrtc_platform STREQUAL cohavora_expected_ohos_platform)
        message(FATAL_ERROR
            "Reviewed WebRTC package targets '${cohavora_webrtc_platform}', expected '${cohavora_expected_ohos_platform}'")
    endif()
endif()

# This public macro selects SDK header layouts and enables the paired E2EE
# overlay's HEVC handling. Keep BoringSSL and private vendor switches out of
# application compilation; only reviewed consumer definitions are accepted.
string(JSON cohavora_webrtc_definition_type TYPE "${cohavora_webrtc_profile}"
    compile_definitions)
if(NOT cohavora_webrtc_definition_type STREQUAL "ARRAY")
    message(FATAL_ERROR "Reviewed WebRTC compile_definitions must be an array")
endif()
string(JSON cohavora_webrtc_definition_count LENGTH "${cohavora_webrtc_profile}"
    compile_definitions)
if(ANDROID)
    if(cohavora_webrtc_definition_count GREATER 0)
        message(FATAL_ERROR "Reviewed Android WebRTC profile must not declare desktop compile definitions")
    endif()
elseif(APPLE AND IOS)
    if(cohavora_webrtc_definition_count GREATER 2)
        message(FATAL_ERROR "Reviewed iOS WebRTC profile declares too many compile definitions")
    endif()
elseif(cohavora_webrtc_is_ohos)
    if(cohavora_webrtc_definition_count GREATER 2)
        message(FATAL_ERROR "Reviewed OHOS WebRTC profile declares too many compile definitions")
    endif()
elseif(cohavora_webrtc_definition_count LESS 1 OR cohavora_webrtc_definition_count GREATER 2)
    message(FATAL_ERROR "Reviewed codec SDK must declare RTC_ENABLE_H265")
endif()
set(cohavora_webrtc_public_definitions)
if(cohavora_webrtc_definition_count GREATER 0)
    math(EXPR cohavora_webrtc_definition_last "${cohavora_webrtc_definition_count} - 1")
    foreach(index RANGE 0 ${cohavora_webrtc_definition_last})
        string(JSON cohavora_webrtc_definition GET "${cohavora_webrtc_profile}"
            compile_definitions ${index})
        if(cohavora_webrtc_definition STREQUAL "RTC_ENABLE_H265")
            list(APPEND cohavora_webrtc_public_definitions "${cohavora_webrtc_definition}")
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32 AND
               cohavora_webrtc_definition STREQUAL "WEBRTC_LINUX_ENCODER_FACTORY_BINDING=1")
            list(APPEND cohavora_webrtc_public_definitions "${cohavora_webrtc_definition}")
        elseif(APPLE AND NOT IOS AND
               cohavora_webrtc_definition STREQUAL "WEBRTC_MAC_VIDEOTOOLBOX_BINDING=1")
            list(APPEND cohavora_webrtc_public_definitions "${cohavora_webrtc_definition}")
        elseif(APPLE AND IOS AND
               cohavora_webrtc_definition STREQUAL "WEBRTC_IOS_VIDEOTOOLBOX_BINDING=1")
            list(APPEND cohavora_webrtc_public_definitions "${cohavora_webrtc_definition}")
        elseif(cohavora_webrtc_is_ohos AND
               cohavora_webrtc_definition STREQUAL "WEBRTC_OHOS_AVCODEC_BINDING=1")
            list(APPEND cohavora_webrtc_public_definitions "${cohavora_webrtc_definition}")
        else()
            message(FATAL_ERROR "Unsupported reviewed WebRTC consumer compile definition")
        endif()
    endforeach()
endif()
list(REMOVE_DUPLICATES cohavora_webrtc_public_definitions)
list(LENGTH cohavora_webrtc_public_definitions cohavora_webrtc_unique_definitions)
if(NOT cohavora_webrtc_unique_definitions EQUAL cohavora_webrtc_definition_count OR
   (NOT ANDROID AND NOT (APPLE AND IOS) AND NOT cohavora_webrtc_is_ohos AND NOT "RTC_ENABLE_H265" IN_LIST cohavora_webrtc_public_definitions))
    message(FATAL_ERROR "Reviewed WebRTC consumer definitions are incomplete or duplicated")
endif()

function(cohavora_verify_webrtc_archive archive expected_hash)
    string(LENGTH "${expected_hash}" hash_length)
    if(NOT hash_length EQUAL 64 OR NOT expected_hash MATCHES "^[0-9A-Fa-f]+$")
        message(FATAL_ERROR "Invalid reviewed WebRTC archive SHA256: ${archive}")
    endif()
    if(NOT EXISTS "${archive}" OR IS_DIRECTORY "${archive}")
        message(FATAL_ERROR "Reviewed WebRTC archive is missing: ${archive}")
    endif()
    file(SHA256 "${archive}" actual_hash)
    string(TOLOWER "${expected_hash}" expected_hash)
    if(NOT actual_hash STREQUAL expected_hash)
        message(FATAL_ERROR "Reviewed WebRTC archive fingerprint mismatch: ${archive}")
    endif()
endfunction()

file(REAL_PATH "${WEBRTC_ROOT}" cohavora_webrtc_real_root)
foreach(config Debug Release)
    string(JSON expected_library GET "${cohavora_webrtc_profile}"
        configurations "${config}" library_sha256)
    if(cohavora_webrtc_is_windows)
        string(JSON runtime_library GET "${cohavora_webrtc_profile}"
            configurations "${config}" runtime_library)
        string(JSON iterator_debug_level GET "${cohavora_webrtc_profile}"
            configurations "${config}" iterator_debug_level)
        if(config STREQUAL "Debug")
            set(expected_runtime "MTd_StaticDebug")
            set(expected_iterator 2)
        else()
            set(expected_runtime "MT_StaticRelease")
            set(expected_iterator 0)
        endif()
        if(NOT runtime_library STREQUAL expected_runtime OR
           NOT iterator_debug_level EQUAL expected_iterator)
            message(FATAL_ERROR "Reviewed WebRTC ${config} CRT/STL profile is incompatible")
        endif()
        set(cohavora_webrtc_archive "${WEBRTC_ROOT}/lib/${config}/webrtc.lib")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(field stdlib cxx11_abi glibcxx_debug rtti pic)
            string(JSON cohavora_webrtc_abi_${field} GET "${cohavora_webrtc_profile}"
                configurations "${config}" abi "${field}")
        endforeach()
        if(NOT cohavora_webrtc_abi_stdlib STREQUAL "libstdc++" OR
           NOT cohavora_webrtc_abi_cxx11_abi EQUAL 1 OR
           cohavora_webrtc_abi_glibcxx_debug OR
           NOT cohavora_webrtc_abi_rtti OR NOT cohavora_webrtc_abi_pic)
            message(FATAL_ERROR "Reviewed WebRTC ${config} Linux C++ ABI is incompatible")
        endif()
        set(cohavora_webrtc_archive "${WEBRTC_ROOT}/lib/${config}/libwebrtc.a")
    elseif(APPLE)
        foreach(field stdlib arch rtti pic)
            string(JSON cohavora_webrtc_abi_${field} GET "${cohavora_webrtc_profile}"
                configurations "${config}" abi "${field}")
        endforeach()
        if(NOT cohavora_webrtc_abi_stdlib STREQUAL "libc++" OR
           NOT cohavora_webrtc_abi_arch STREQUAL "arm64" OR
           NOT cohavora_webrtc_abi_rtti OR NOT cohavora_webrtc_abi_pic)
            message(FATAL_ERROR "Reviewed WebRTC ${config} Apple arm64 C++ ABI is incompatible")
        endif()
        set(cohavora_webrtc_archive "${WEBRTC_ROOT}/lib/${config}/libwebrtc.a")
    elseif(ANDROID)
        set(cohavora_webrtc_archive "${WEBRTC_ROOT}/lib/${config}/libwebrtc.a")
    elseif(cohavora_webrtc_is_ohos)
        foreach(field stdlib arch rtti pic)
            string(JSON cohavora_webrtc_abi_${field} GET "${cohavora_webrtc_profile}"
                configurations "${config}" abi "${field}")
        endforeach()
        if(NOT cohavora_webrtc_abi_stdlib STREQUAL "libc++" OR
           NOT cohavora_webrtc_abi_arch STREQUAL cohavora_expected_ohos_arch OR
           NOT cohavora_webrtc_abi_rtti OR NOT cohavora_webrtc_abi_pic)
            message(FATAL_ERROR "Reviewed WebRTC ${config} OHOS (${cohavora_expected_ohos_arch}) C++ ABI is incompatible")
        endif()
        set(cohavora_webrtc_archive "${WEBRTC_ROOT}/lib/${config}/libwebrtc.a")
    else()
        message(FATAL_ERROR "No reviewed WebRTC package integration for ${CMAKE_SYSTEM_NAME}")
    endif()
    cohavora_verify_webrtc_archive(
        "${cohavora_webrtc_archive}" "${expected_library}")

    set(external_count 0)
    string(JSON external_type ERROR_VARIABLE external_type_err TYPE "${cohavora_webrtc_profile}"
        configurations "${config}" external_static_libraries)
    if(NOT external_type_err AND external_type STREQUAL "OBJECT")
        string(JSON external_count LENGTH "${cohavora_webrtc_profile}"
            configurations "${config}" external_static_libraries)
    endif()
    if(external_count LESS 1 AND cohavora_webrtc_is_windows)
        message(FATAL_ERROR "Reviewed codec SDK ${config} has no external static libraries")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND external_count GREATER 1)
        message(FATAL_ERROR "Reviewed Linux codec SDK may contain at most the optional x265 dependency")
    endif()
    set(external_archives)
    if(external_count GREATER 0)
        math(EXPR external_last "${external_count} - 1")
        foreach(index RANGE 0 ${external_last})
            string(JSON external_name MEMBER "${cohavora_webrtc_profile}"
                configurations "${config}" external_static_libraries ${index})
            string(JSON relative_path GET "${cohavora_webrtc_profile}"
                configurations "${config}" external_static_libraries "${external_name}" relative_path)
            string(JSON external_hash GET "${cohavora_webrtc_profile}"
                configurations "${config}" external_static_libraries "${external_name}" sha256)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
               (NOT external_name STREQUAL "x265" OR
                NOT relative_path STREQUAL "lib/${config}/libx265.a"))
                message(FATAL_ERROR "Unsupported reviewed Linux codec dependency: ${external_name}")
            endif()
            string(FIND "${relative_path}" "\\" backslash_index)
            string(FIND "${relative_path}" ":" colon_index)
            string(FIND "${relative_path}" ";" semicolon_index)
            if(NOT external_name MATCHES "^[A-Za-z0-9_]+$" OR
               IS_ABSOLUTE "${relative_path}" OR
               relative_path STREQUAL "" OR
               relative_path MATCHES "(^|/)\\.\\.(/|$)" OR
               NOT backslash_index EQUAL -1 OR
               NOT colon_index EQUAL -1 OR
               NOT semicolon_index EQUAL -1)
                message(FATAL_ERROR "Unsafe reviewed WebRTC external archive path: ${relative_path}")
            endif()
            set(archive "${WEBRTC_ROOT}/${relative_path}")
            file(REAL_PATH "${archive}" archive_real)
            string(FIND "${archive_real}" "${cohavora_webrtc_real_root}/" root_index)
            if(NOT root_index EQUAL 0)
                message(FATAL_ERROR "Reviewed WebRTC external archive escapes SDK root: ${relative_path}")
            endif()
            cohavora_verify_webrtc_archive("${archive}" "${external_hash}")
            if(external_name STREQUAL "x265")
                set(cohavora_webrtc_${config}_has_x265 ON)
                set(cohavora_webrtc_has_x265 ON)
            endif()
            list(APPEND external_archives "${archive}")
        endforeach()
    endif()
    set(cohavora_webrtc_${config}_external_archives "${external_archives}")
endforeach()
if(NOT cohavora_webrtc_Debug_has_x265 STREQUAL cohavora_webrtc_Release_has_x265)
    message(FATAL_ERROR "Reviewed WebRTC Debug and Release profiles must agree on optional x265 presence")
endif()

if(cohavora_webrtc_is_ohos)
    set(cohavora_ohos_debug_args "${WEBRTC_ROOT}/metadata/build/Debug/args.gn")
    set(cohavora_ohos_release_args "${WEBRTC_ROOT}/metadata/build/Release/args.gn")
    set(cohavora_ohos_has_debug_args FALSE)
    set(cohavora_ohos_has_release_args FALSE)
    if(EXISTS "${cohavora_ohos_debug_args}")
        set(cohavora_ohos_has_debug_args TRUE)
    endif()
    if(EXISTS "${cohavora_ohos_release_args}")
        set(cohavora_ohos_has_release_args TRUE)
    endif()
    if(NOT cohavora_ohos_has_debug_args STREQUAL cohavora_ohos_has_release_args)
        message(FATAL_ERROR "Reviewed OHOS WebRTC SDK must provide both Debug and Release args.gn")
    endif()
    if(cohavora_ohos_has_debug_args AND cohavora_ohos_has_release_args)
        if(NOT CMAKE_SCRIPT_MODE_FILE)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${cohavora_ohos_debug_args}"
                "${cohavora_ohos_release_args}")
        endif()
        foreach(cohavora_ohos_cfg Debug Release)
            if(cohavora_ohos_cfg STREQUAL "Debug")
                set(cohavora_ohos_cfg_args "${cohavora_ohos_debug_args}")
            else()
                set(cohavora_ohos_cfg_args "${cohavora_ohos_release_args}")
            endif()
            file(STRINGS "${cohavora_ohos_cfg_args}" cohavora_ohos_args_lines)
            set(cohavora_ohos_${cohavora_ohos_cfg}_no_libaom OFF)
            foreach(cohavora_ohos_line IN LISTS cohavora_ohos_args_lines)
                if(cohavora_ohos_line MATCHES "^[ \t]*enable_libaom[ \t]*=[ \t]*false([ \t]*#.*)?$")
                    set(cohavora_ohos_${cohavora_ohos_cfg}_no_libaom ON)
                elseif(cohavora_ohos_line MATCHES "^[ \t]*enable_libaom[ \t]*=[ \t]*true([ \t]*#.*)?$")
                    set(cohavora_ohos_${cohavora_ohos_cfg}_no_libaom OFF)
                endif()
            endforeach()
        endforeach()
        if(NOT cohavora_ohos_Debug_no_libaom STREQUAL cohavora_ohos_Release_no_libaom)
            message(FATAL_ERROR "Reviewed OHOS WebRTC Debug and Release args.gn must agree on enable_libaom")
        endif()
        if(cohavora_ohos_Release_no_libaom)
            set(COHAVORA_WEBRTC_DISABLE_LIBAOM_AV1_ENCODER ON)
        endif()
    endif()
endif()

# Linux driver execution is an SDK contract, not a consumer definition inferred
# from the presence of a header. Older synchronous candidates remain usable with
# hardware disabled, but cannot enter the product hardware selection path.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_LINUX_HW_ENCODERS)
    if(NOT "WEBRTC_LINUX_ENCODER_FACTORY_BINDING=1" IN_LIST cohavora_webrtc_public_definitions)
        message(FATAL_ERROR "Linux hardware SDK requires publication-owned encoder factory binding")
    endif()
    string(JSON binding_abi GET "${cohavora_webrtc_profile}"
        linux_publication_factory_binding abi)
    string(JSON binding_header_hash GET "${cohavora_webrtc_profile}"
        linux_publication_factory_binding public_sender_header_sha256)
    if(NOT binding_abi STREQUAL "rtp_sender_owned_factory_v1")
        message(FATAL_ERROR "Unsupported Linux publication factory binding ABI")
    endif()
    cohavora_verify_webrtc_archive(
        "${WEBRTC_ROOT}/include/api/rtp_sender_interface.h" "${binding_header_hash}")
    if(NOT CMAKE_SCRIPT_MODE_FILE)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${WEBRTC_ROOT}/include/api/rtp_sender_interface.h")
    endif()
    set(cohavora_linux_backend_count 0)
    foreach(backend NVENC QSV VAAPI)
        if(backend STREQUAL "NVENC")
            set(backend_key linux_nvenc_cuda)
            set(factory_name CreateLinuxNvencVideoEncoder)
            set(factory_header modules/video_coding/codecs/external/linux_nvenc_video_encoder.h)
        elseif(backend STREQUAL "QSV")
            set(backend_key linux_qsv_vaapi)
            set(factory_name CreateLinuxQsvVideoEncoder)
            set(factory_header modules/video_coding/codecs/external/linux_qsv_video_encoder.h)
        else()
            set(backend_key linux_vaapi)
            set(factory_name CreateLinuxVaapiVideoEncoder)
            set(factory_header modules/video_coding/codecs/external/linux_vaapi_video_encoder.h)
        endif()
        string(JSON backend_compiled ERROR_VARIABLE backend_missing
            GET "${cohavora_webrtc_profile}" compiled_backends "${backend_key}" compiled)
        if(backend_missing)
            continue()
        endif()
        string(JSON backend_compiled_type TYPE "${cohavora_webrtc_profile}"
            compiled_backends "${backend_key}" compiled)
        if(NOT backend_compiled_type STREQUAL "BOOLEAN")
            message(FATAL_ERROR "Linux encoder compiled flag must be boolean: ${backend_key}")
        endif()
        if(NOT backend_compiled)
            continue()
        endif()
        string(JSON backend_execution GET "${cohavora_webrtc_profile}"
            compiled_backends "${backend_key}" execution_model)
        string(JSON backend_factory GET "${cohavora_webrtc_profile}"
            compiled_backends "${backend_key}" explicit_factory)
        string(JSON backend_header_hash GET "${cohavora_webrtc_profile}"
            compiled_backends "${backend_key}" public_factory_header_sha256)
        if(NOT backend_execution STREQUAL "bounded_worker_v1" OR
           NOT backend_factory STREQUAL factory_name)
            message(FATAL_ERROR "Unsupported Linux encoder execution contract: ${backend_key}")
        endif()
        cohavora_verify_webrtc_archive(
            "${WEBRTC_ROOT}/include/${factory_header}" "${backend_header_hash}")
        if(NOT CMAKE_SCRIPT_MODE_FILE)
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${WEBRTC_ROOT}/include/${factory_header}")
        endif()
        if(backend STREQUAL "VAAPI")
            string(JSON runtime_path GET "${cohavora_webrtc_profile}"
                compiled_backends "${backend_key}" runtime_relative_path)
            string(JSON runtime_hash GET "${cohavora_webrtc_profile}"
                compiled_backends "${backend_key}" runtime_sha256)
            string(JSON runtime_abi GET "${cohavora_webrtc_profile}"
                compiled_backends "${backend_key}" runtime_abi)
            if(NOT runtime_path STREQUAL
                    "runtime/linux-x86_64/libcohavora_vaapi_runtime.so.1" OR
               NOT runtime_abi EQUAL 2)
                message(FATAL_ERROR "Unsupported Linux VAAPI runtime contract")
            endif()
            set(COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME "${WEBRTC_ROOT}/${runtime_path}")
            file(REAL_PATH "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}" runtime_real)
            string(FIND "${runtime_real}" "${cohavora_webrtc_real_root}/" runtime_root)
            if(NOT runtime_root EQUAL 0)
                message(FATAL_ERROR "Linux VAAPI runtime escapes the SDK root")
            endif()
            cohavora_verify_webrtc_archive(
                "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}" "${runtime_hash}")
            if(NOT CMAKE_SCRIPT_MODE_FILE)
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                    "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}")
            endif()
        endif()
        set(COHAVORA_WEBRTC_HAS_LINUX_${backend} ON)
        math(EXPR cohavora_linux_backend_count "${cohavora_linux_backend_count} + 1")
    endforeach()
    if(cohavora_linux_backend_count EQUAL 0)
        message(FATAL_ERROR "The selected SDK contains no reviewed Linux hardware encoder")
    endif()
endif()

# Enable extension sources only after all reviewed SDK/dependency archives
# have passed their fingerprint and ABI checks.
if(cohavora_webrtc_is_windows)
    set(COHAVORA_WEBRTC_HAS_BACKEND_ENCODERS ON)
    if(cohavora_webrtc_has_x265)
        set(COHAVORA_WEBRTC_HAS_X265_ENCODER ON)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(cohavora_webrtc_has_x265)
        set(COHAVORA_WEBRTC_HAS_X265_ENCODER ON)
    endif()
endif()

if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug")
    set(cohavora_webrtc_debug_external_archives
        "${cohavora_webrtc_Debug_external_archives}")
else()
    set(cohavora_webrtc_debug_external_archives
        "${cohavora_webrtc_Release_external_archives}")
endif()
if(TARGET cohavora_webrtc_sdk)
    target_compile_definitions(cohavora_webrtc_sdk INTERFACE ${cohavora_webrtc_public_definitions})
    if(TARGET cohavora_kernel_rtc)
        # Core exposes WebRTC headers publicly but links the SDK privately.
        # Carry only this header ABI requirement to application/test users.
        target_compile_definitions(cohavora_kernel_rtc PUBLIC ${cohavora_webrtc_public_definitions})
        if(COHAVORA_WEBRTC_DISABLE_LIBAOM_AV1_ENCODER)
            target_compile_definitions(cohavora_kernel_rtc PRIVATE COHAVORA_DISABLE_LIBAOM_AV1_ENCODER=1)
        endif()
        if(NOT COHAVORA_BUILD_KERNEL_ONLY)
            if(cohavora_webrtc_is_windows)
                target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_HAS_BACKEND_ENCODERS=1)
                if(COHAVORA_WEBRTC_HAS_X265_ENCODER)
                    target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_HAS_X265_ENCODER=1)
                endif()
            else()
                if(COHAVORA_WEBRTC_HAS_X265_ENCODER)
                    target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_HAS_X265_ENCODER=1)
                endif()
                if(COHAVORA_LINUX_HW_ENCODERS)
                    target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_HAS_LINUX_HW_ENCODERS=1)
                    foreach(backend NVENC QSV VAAPI)
                        if(COHAVORA_WEBRTC_HAS_LINUX_${backend})
                            target_compile_definitions(cohavora_kernel_rtc PUBLIC COHAVORA_HAS_LINUX_${backend}=1)
                        endif()
                    endforeach()
                endif()
            endif()
        endif()
    endif()
    if(cohavora_webrtc_is_windows)
        foreach(archive IN LISTS cohavora_webrtc_debug_external_archives)
            target_link_libraries(cohavora_webrtc_sdk INTERFACE
                "$<$<CONFIG:Debug>:${archive}>")
        endforeach()
        foreach(archive IN LISTS cohavora_webrtc_Release_external_archives)
            target_link_libraries(cohavora_webrtc_sdk INTERFACE
                "$<$<NOT:$<CONFIG:Debug>>:${archive}>")
        endforeach()
    endif()
endif()
message(STATUS "[WebRTC] Reviewed codec SDK archives verified: ${cohavora_webrtc_package_id}")
