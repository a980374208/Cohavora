# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

if(CPACK_BUILD_CONFIG AND NOT CPACK_BUILD_CONFIG STREQUAL "Release")
    string(APPEND CPACK_PACKAGE_FILE_NAME "-${CPACK_BUILD_CONFIG}")
endif()

if(CPACK_GENERATOR STREQUAL "NSIS")
    string(APPEND CPACK_PACKAGE_FILE_NAME "-Setup")
endif()

if(CPACK_GENERATOR MATCHES "^(TXZ|TGZ)$")
    # Strip built install(TARGETS) binaries in portable archives; install(FILES)
    # prebuilt SDK/LGPL DSOs are never touched by CMAKE_INSTALL_DO_STRIP.
    set(CPACK_STRIP_FILES TRUE)
endif()
