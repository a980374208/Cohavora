# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# The Linux package uses system desktop/media libraries. Only the application
# and its own renderer modules belong in the payload; never copy a dev sysroot.
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    message(FATAL_ERROR "The Ubuntu package profile currently supports amd64 only")
endif()

# Keep the resolved build input private to this build tree, including defaults.
get_filename_component(cohavora_linux_webrtc_root "${WEBRTC_ROOT}" ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
set(COHAVORA_LINUX_PACKAGE_WEBRTC_ROOT "${cohavora_linux_webrtc_root}" CACHE INTERNAL
    "WebRTC input used by Linux packaging")

set(cohavora_linux_payload "lib/cohavora")
install(TARGETS cohavora_app RUNTIME DESTINATION "${cohavora_linux_payload}")
if(COHAVORA_STAGE_EXTERNAL_TRANSLATIONS AND TARGET cohavora_ui_translations)
    get_target_property(_cohavora_ext_qm_files cohavora_ui_translations COHAVORA_EXTERNAL_QM_FILES)
    if(_cohavora_ext_qm_files)
        install(FILES ${_cohavora_ext_qm_files} DESTINATION "${cohavora_linux_payload}/translations")
    endif()
    unset(_cohavora_ext_qm_files)
endif()
set_target_properties(cohavora_app PROPERTIES
    INSTALL_RPATH "" INSTALL_RPATH_USE_LINK_PATH FALSE)
option(COHAVORA_LINUX_EMBED_VAAPI_SOURCE
    "Embed LGPL VAAPI source and relink kit inside binary DEB/TXZ packages (default OFF; ship companion archive)"
    OFF)

if(COHAVORA_WEBRTC_HAS_LINUX_VAAPI)
    set_property(TARGET cohavora_app PROPERTY INSTALL_RPATH "$ORIGIN")
    install(FILES "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}"
        DESTINATION "${cohavora_linux_payload}")
    # Keep the delivered source/relink layout identical to the SDK: relink.py
    # resolves its corresponding source relative to this document root.
    set(cohavora_vaapi_documents "share/doc/cohavora/third-party/webrtc-vaapi")
    if(COHAVORA_LINUX_EMBED_VAAPI_SOURCE)
        set(cohavora_vaapi_materials source/vaapi relink/vaapi licenses/vaapi)
    else()
        set(cohavora_vaapi_materials licenses/vaapi)
    endif()
    foreach(material IN LISTS cohavora_vaapi_materials)
        if(NOT IS_DIRECTORY "${WEBRTC_ROOT}/${material}")
            message(FATAL_ERROR "Linux VAAPI package lacks corresponding material: ${material}")
        endif()
        get_filename_component(parent "${material}" DIRECTORY)
        install(DIRECTORY "${WEBRTC_ROOT}/${material}"
            DESTINATION "${cohavora_vaapi_documents}/${parent}")
    endforeach()
    foreach(metadata package.json checksums.sha256)
        if(NOT EXISTS "${WEBRTC_ROOT}/metadata/${metadata}")
            message(FATAL_ERROR "Linux VAAPI package lacks SDK metadata: ${metadata}")
        endif()
        install(FILES "${WEBRTC_ROOT}/metadata/${metadata}"
            DESTINATION "${cohavora_vaapi_documents}/metadata")
    endforeach()
    file(SHA256 "${WEBRTC_ROOT}/metadata/package.json" cohavora_vaapi_profile_sha256)
    get_filename_component(cohavora_vaapi_runtime_name
        "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}" NAME)
    set(cohavora_vaapi_companion_archive "cohavora-vaapi-source-relink-${PROJECT_VERSION}.tar.xz")
    if(COHAVORA_LINUX_EMBED_VAAPI_SOURCE)
        set(cohavora_vaapi_source_mode "embedded")
        set(cohavora_vaapi_readme_text "# Isolated VAAPI runtime\n\nThe runtime in ../../../../../lib/cohavora/ is paired with the SDK profile in metadata/package.json. Its corresponding FFmpeg archive, exact patch and runtime sources are in source/vaapi/.\n\nLicenses are in licenses/vaapi/. Rebuild/relink instructions and the linkable objects are in relink/vaapi/README.md and relink/vaapi/relink.py. Keep this directory layout when copying those materials. Rebuilding does not validate GPU encoding or resource retirement.\n")
    else()
        set(cohavora_vaapi_source_mode "companion_archive")
        set(cohavora_vaapi_readme_text "# Isolated VAAPI runtime\n\nThe runtime in ../../../../../lib/cohavora/ is paired with the SDK profile in metadata/package.json. Licenses are in licenses/vaapi/.\n\nPer LGPLv2.1 section 6, the corresponding FFmpeg source archive, exact patches, rebuild/relink instructions, and linkable objects (source/vaapi/ and relink/vaapi/) are distributed alongside this release as the companion archive '${cohavora_vaapi_companion_archive}' (verified by '${cohavora_vaapi_companion_archive}-sha256sums.txt'). Extract that archive at the release document root to restore source/vaapi/ and relink/vaapi/ with the identical layout.\n")
    endif()
    file(WRITE "${CMAKE_BINARY_DIR}/packaging/linux/vaapi-delivery.json"
        "{\n  \"schema\": 1,\n  \"sdk_profile_sha256\": \"${cohavora_vaapi_profile_sha256}\",\n  \"runtime_file\": \"${cohavora_vaapi_runtime_name}\",\n  \"source_delivery_mode\": \"${cohavora_vaapi_source_mode}\",\n  \"companion_archive\": \"${cohavora_vaapi_companion_archive}\",\n  \"hardware_validation\": \"NOT_RUN\"\n}\n")
    file(WRITE "${CMAKE_BINARY_DIR}/packaging/linux/vaapi-README.md"
        "${cohavora_vaapi_readme_text}")
    install(FILES "${CMAKE_BINARY_DIR}/packaging/linux/vaapi-delivery.json"
        DESTINATION "${cohavora_vaapi_documents}" RENAME delivery.json)
    install(FILES "${CMAKE_BINARY_DIR}/packaging/linux/vaapi-README.md"
        DESTINATION "${cohavora_vaapi_documents}" RENAME README.md)
else()
    file(REMOVE "${CMAKE_BINARY_DIR}/packaging/linux/vaapi-delivery.json")
endif()
foreach(backend IN ITEMS dx11 opengl)
    if(TARGET cohavora_render_${backend})
        install(TARGETS cohavora_render_${backend}
            LIBRARY DESTINATION "${cohavora_linux_payload}/renderers")
        set_target_properties(cohavora_render_${backend} PROPERTIES
            INSTALL_RPATH "" INSTALL_RPATH_USE_LINK_PATH FALSE)
    endif()
endforeach()
install(PROGRAMS "${PROJECT_SOURCE_DIR}/packaging/linux/cohavora"
    DESTINATION bin)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/org.cohavora.Cohavora.desktop"
    DESTINATION share/applications)
install(FILES "${PROJECT_SOURCE_DIR}/src/ui/icons/cohavora.svg"
    DESTINATION share/icons/hicolor/scalable/apps RENAME org.cohavora.Cohavora.svg)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE"
    DESTINATION share/doc/cohavora)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/linux/README.md"
    DESTINATION share/doc/cohavora RENAME linux-package.md)
if(IS_DIRECTORY "${WEBRTC_ROOT}/licenses")
    install(DIRECTORY "${WEBRTC_ROOT}/licenses/"
        DESTINATION share/doc/cohavora/third-party/webrtc)
endif()
if(IS_DIRECTORY "${QT_ROOT}/licenses")
    install(DIRECTORY "${QT_ROOT}/licenses/"
        DESTINATION share/doc/cohavora/third-party/qt)
endif()
# package.py collects the matching Qt source notices without changing the SDK.
# This generated directory is packaging input, never an alternative SDK prefix.
install(DIRECTORY "${CMAKE_BINARY_DIR}/packaging/linux/third-party/qt/"
    DESTINATION share/doc/cohavora/third-party/qt OPTIONAL)
install(FILES "${CMAKE_BINARY_DIR}/packaging/linux/source-provenance.json"
    DESTINATION share/doc/cohavora OPTIONAL)
if(VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
    file(GLOB cohavora_port_copyrights
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
    foreach(copyright IN LISTS cohavora_port_copyrights)
        get_filename_component(port_directory "${copyright}" DIRECTORY)
        get_filename_component(port "${port_directory}" NAME)
        install(FILES "${copyright}"
            DESTINATION "share/doc/cohavora/third-party/vcpkg/${port}")
    endforeach()
endif()

execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    OUTPUT_VARIABLE cohavora_linux_source_head OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
string(TIMESTAMP cohavora_linux_package_configured_utc "%Y-%m-%dT%H:%M:%SZ" UTC)
set(cohavora_linux_package_audio false)
if(COHAVORA_LINUX_SYSTEM_AUDIO_VERIFIED)
    set(cohavora_linux_package_audio true)
endif()
set(cohavora_ubuntu_version_id "22.04")
if(EXISTS "/etc/os-release")
    file(STRINGS "/etc/os-release" cohavora_os_release_version_line
        REGEX "^VERSION_ID=")
    if(cohavora_os_release_version_line)
        list(GET cohavora_os_release_version_line 0 cohavora_os_release_version_line)
        string(REGEX REPLACE "^VERSION_ID=\"?([^\"]+)\"?$" "\\1"
            cohavora_detected_version_id "${cohavora_os_release_version_line}")
        if(cohavora_detected_version_id)
            set(cohavora_ubuntu_version_id "${cohavora_detected_version_id}")
        endif()
    endif()
endif()
set(cohavora_linux_package_platform "ubuntu-${cohavora_ubuntu_version_id}-amd64")
# A packaging correction can advance the Debian revision without inventing a
# new application version. Keep payload metadata and the DEB control aligned.
set(CPACK_DEBIAN_PACKAGE_RELEASE "1" CACHE STRING "Cohavora Debian package revision")
if(NOT CPACK_DEBIAN_PACKAGE_RELEASE MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "CPACK_DEBIAN_PACKAGE_RELEASE must be a positive integer")
endif()
configure_file("${PROJECT_SOURCE_DIR}/packaging/linux/build-info.json.in"
    "${CMAKE_CURRENT_BINARY_DIR}/packaging/linux/build-info.json" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/packaging/linux/build-info.json"
    DESTINATION share/doc/cohavora)

set(CPACK_PACKAGE_NAME "Cohavora")
set(CPACK_PACKAGE_VENDOR "Cohavora")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Cohavora desktop meeting client")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
set(CPACK_SYSTEM_NAME "Ubuntu${cohavora_ubuntu_version_id}-amd64")
set(CPACK_PACKAGE_FILE_NAME "Cohavora-${PROJECT_VERSION}-${CPACK_SYSTEM_NAME}")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_GENERATOR "DEB;TXZ")
set(CPACK_DEBIAN_COMPRESSION_TYPE "zstd" CACHE STRING "Debian package compression type (zstd or xz)")
set(CPACK_DEBIAN_PACKAGE_NAME "cohavora")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Cohavora contributors")
set(CPACK_DEBIAN_PACKAGE_SECTION "net")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# PipeWire is loaded by SONAME rather than linked. A Secret Service daemon is
# optional: credentials stay in memory when no supported keyring is available.
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libpipewire-0.3-0t64 (>= 1.0) | libpipewire-0.3-0 (>= 0.3.48), xdg-desktop-portal")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "xdg-desktop-portal-gnome, gnome-keyring")
set(CPACK_DEBIAN_DEBUGINFO_PACKAGE ON)
if(COHAVORA_WEBRTC_HAS_LINUX_VAAPI)
    # CPackDeb otherwise strips every unstripped ELF and adds a debug link,
    # including this prebuilt DSO whose original SHA is part of the SDK ABI.
    # Keep ordinary application/renderer debug splitting unchanged.
    find_program(cohavora_package_python NAMES python3 REQUIRED)
    file(SHA256 "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}" cohavora_vaapi_runtime_sha256)
    set(cohavora_objcopy_guard "${PROJECT_SOURCE_DIR}/packaging/linux/objcopy_guard.py")
    file(SHA256 "${cohavora_objcopy_guard}" cohavora_objcopy_guard_sha256)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${cohavora_objcopy_guard}")
    set(CPACK_OBJCOPY_EXECUTABLE
        "${cohavora_package_python};${cohavora_objcopy_guard};--objcopy;${CMAKE_OBJCOPY};--runtime-sha256;${cohavora_vaapi_runtime_sha256};--guard-sha256;${cohavora_objcopy_guard_sha256};--")
endif()
if(NOT CMAKE_CONFIGURATION_TYPES AND CMAKE_BUILD_TYPE)
    set(CPACK_BUILD_CONFIG "${CMAKE_BUILD_TYPE}")
endif()
set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_LIST_DIR}/CohavoraCPackOptions.cmake")
set(CPACK_PRE_BUILD_SCRIPTS "${CMAKE_CURRENT_LIST_DIR}/CohavoraLinuxPackagePreflight.cmake")
set(CPACK_COHAVORA_VAAPI_MODE "${cohavora_vaapi_source_mode}")
set(CPACK_COHAVORA_SOURCE_DIR "${PROJECT_SOURCE_DIR}")
set(CPACK_COHAVORA_BINARY_DIR "${CMAKE_BINARY_DIR}")
include(CPack)
