# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# Run after installation into CPack's staging tree, before generating any package.
# Refuse incomplete release metadata even when CPack was invoked directly.
set(payload "${CPACK_TEMPORARY_DIRECTORY}/usr")
foreach(required IN ITEMS
        lib/cohavora/Cohavora
        bin/cohavora
        share/applications/org.cohavora.Cohavora.desktop
        share/doc/cohavora/LICENSE
        share/doc/cohavora/build-info.json
        share/doc/cohavora/source-provenance.json)
    if(NOT EXISTS "${payload}/${required}")
        message(FATAL_ERROR "Linux package input missing: ${required}. Use packaging/linux/package.py.")
    endif()
endforeach()
find_program(cohavora_package_python NAMES python3 REQUIRED)
execute_process(COMMAND "${cohavora_package_python}"
    "${CPACK_COHAVORA_SOURCE_DIR}/packaging/linux/package.py"
    --build-dir "${CPACK_COHAVORA_BINARY_DIR}" --verify-inputs
    RESULT_VARIABLE identity_result)
if(NOT identity_result EQUAL 0)
    message(FATAL_ERROR "Linux package provenance does not match the source/build inputs")
endif()
foreach(dependency IN ITEMS qt webrtc vcpkg)
    file(GLOB_RECURSE notices "${payload}/share/doc/cohavora/third-party/${dependency}/*")
    if(NOT notices)
        message(FATAL_ERROR "Linux package requires the ${dependency} license notices")
    endif()
endforeach()
set(vaapi_root "${payload}/share/doc/cohavora/third-party/webrtc-vaapi")
if(CPACK_COHAVORA_VAAPI_MODE OR EXISTS "${vaapi_root}/delivery.json")
    file(READ "${vaapi_root}/delivery.json" vaapi_delivery)
    string(JSON vaapi_mode GET "${vaapi_delivery}" source_delivery_mode)
    if(NOT vaapi_mode STREQUAL CPACK_COHAVORA_VAAPI_MODE)
        message(FATAL_ERROR "VAAPI delivery mode differs from configuration")
    endif()
    if(vaapi_mode STREQUAL "companion_archive")
        file(GLOB_RECURSE vaapi_licenses "${vaapi_root}/licenses/*")
        if(NOT vaapi_licenses)
            message(FATAL_ERROR "Linux VAAPI companion-archive package still requires licenses/vaapi notices")
        endif()
        file(READ "${payload}/share/doc/cohavora/source-provenance.json" provenance)
        string(JSON companion GET "${provenance}" vaapi_companion)
        string(JSON name GET "${companion}" archive)
        string(JSON expected_name GET "${vaapi_delivery}" companion_archive)
        string(JSON sdk GET "${companion}" sdk_profile_sha256)
        string(JSON expected_sdk GET "${vaapi_delivery}" sdk_profile_sha256)
        file(SHA256 "${vaapi_root}/metadata/package.json" staged_sdk)
        if(NOT name STREQUAL expected_name OR NOT name MATCHES "^[A-Za-z0-9._-]+[.]tar[.]xz$"
                OR NOT sdk STREQUAL expected_sdk OR NOT sdk STREQUAL staged_sdk)
            message(FATAL_ERROR "VAAPI companion name or SDK identity mismatch")
        endif()
        set(archive "${CPACK_PACKAGE_DIRECTORY}/${name}")
        string(JSON expected_sha GET "${companion}" sha256)
        file(SHA256 "${archive}" archive_sha)
        file(READ "${archive}-sha256sums.txt" checksum)
        string(STRIP "${checksum}" checksum)
        if(NOT archive_sha STREQUAL expected_sha OR NOT checksum STREQUAL "${archive_sha}  ${name}")
            message(FATAL_ERROR "VAAPI companion archive or checksum mismatch")
        endif()
    endif()
endif()
