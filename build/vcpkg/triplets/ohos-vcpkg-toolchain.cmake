# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# Chainloaded CMake toolchain for OpenHarmony / HarmonyOS NEXT (OHOS) vcpkg ports.
# Resolves OHOS_ARCH from VCPKG_TARGET_ARCHITECTURE when invoked via vcpkg triplets,
# chainloads the spaceless OHOS NDK ohos.toolchain.cmake, and applies vcpkg triplet flags.

if(NOT DEFINED OHOS_ARCH OR OHOS_ARCH STREQUAL "")
    if(VCPKG_TARGET_ARCHITECTURE STREQUAL "x64")
        set(OHOS_ARCH "x86_64")
    elseif(VCPKG_TARGET_ARCHITECTURE STREQUAL "arm64")
        set(OHOS_ARCH "arm64-v8a")
    elseif(VCPKG_TARGET_ARCHITECTURE STREQUAL "arm")
        set(OHOS_ARCH "armeabi-v7a")
    else()
        message(FATAL_ERROR "Unsupported VCPKG_TARGET_ARCHITECTURE for OHOS: '${VCPKG_TARGET_ARCHITECTURE}'")
    endif()
endif()
set(OHOS_ARCH "${OHOS_ARCH}" CACHE STRING "OHOS ABI architecture")

if(NOT DEFINED OHOS_STL OR OHOS_STL STREQUAL "")
    set(OHOS_STL "c++_shared")
endif()
set(OHOS_STL "${OHOS_STL}" CACHE STRING "OHOS C++ STL")

if(NOT DEFINED OHOS_COMPATIBLE_SDK_VERSION OR OHOS_COMPATIBLE_SDK_VERSION STREQUAL "")
    set(OHOS_COMPATIBLE_SDK_VERSION "20.0.0")
endif()
set(OHOS_COMPATIBLE_SDK_VERSION "${OHOS_COMPATIBLE_SDK_VERSION}" CACHE STRING "OHOS compatible SDK version")

set(_cohavora_ohos_sdk_native "")
if(DEFINED OHOS_SDK_NATIVE AND NOT "${OHOS_SDK_NATIVE}" STREQUAL "")
    file(TO_CMAKE_PATH "${OHOS_SDK_NATIVE}" _cohavora_ohos_sdk_native)
elseif(DEFINED ENV{OHOS_SDK_NATIVE} AND NOT "$ENV{OHOS_SDK_NATIVE}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{OHOS_SDK_NATIVE}" _cohavora_ohos_sdk_native)
elseif(DEFINED ENV{DEVECO_SDK_HOME} AND NOT "$ENV{DEVECO_SDK_HOME}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{DEVECO_SDK_HOME}/default/openharmony/native" _cohavora_deveco_native)
    if(EXISTS "${_cohavora_deveco_native}/build/cmake/ohos.toolchain.cmake")
        set(_cohavora_ohos_sdk_native "${_cohavora_deveco_native}")
    endif()
    unset(_cohavora_deveco_native)
endif()

if(_cohavora_ohos_sdk_native STREQUAL "" OR NOT EXISTS "${_cohavora_ohos_sdk_native}/build/cmake/ohos.toolchain.cmake")
    message(FATAL_ERROR
        "OHOS SDK native directory not found. Set environment variable OHOS_SDK_NATIVE "
        "to the OpenHarmony native SDK directory containing build/cmake/ohos.toolchain.cmake.")
endif()

include("${_cohavora_ohos_sdk_native}/build/cmake/ohos.toolchain.cmake")

if(NOT _VCPKG_OHOS_TOOLCHAIN)
    set(_VCPKG_OHOS_TOOLCHAIN 1)

    if(POLICY CMP0056)
        cmake_policy(SET CMP0056 NEW)
    endif()
    if(POLICY CMP0066)
        cmake_policy(SET CMP0066 NEW)
    endif()
    if(POLICY CMP0067)
        cmake_policy(SET CMP0067 NEW)
    endif()
    if(POLICY CMP0137)
        cmake_policy(SET CMP0137 NEW)
    endif()

    list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
        OHOS_STL
        OHOS_COMPATIBLE_SDK_VERSION
        VCPKG_CRT_LINKAGE
        VCPKG_TARGET_ARCHITECTURE
        VCPKG_C_FLAGS
        VCPKG_CXX_FLAGS
        VCPKG_C_FLAGS_DEBUG
        VCPKG_CXX_FLAGS_DEBUG
        VCPKG_C_FLAGS_RELEASE
        VCPKG_CXX_FLAGS_RELEASE
        VCPKG_LINKER_FLAGS
        VCPKG_LINKER_FLAGS_RELEASE
        VCPKG_LINKER_FLAGS_DEBUG
    )

    if(NOT DEFINED CMAKE_ASM_COMPILER)
        set(CMAKE_ASM_COMPILER "${TOOLCHAIN_BIN_PATH}/clang${HOST_SYSTEM_EXE_SUFFIX}")
    endif()
    if(NOT DEFINED CMAKE_NM)
        set(CMAKE_NM "${TOOLCHAIN_BIN_PATH}/llvm-nm${HOST_SYSTEM_EXE_SUFFIX}" CACHE FILEPATH "nm")
    endif()
    if(NOT DEFINED CMAKE_OBJCOPY)
        set(CMAKE_OBJCOPY "${TOOLCHAIN_BIN_PATH}/llvm-objcopy${HOST_SYSTEM_EXE_SUFFIX}" CACHE FILEPATH "objcopy")
    endif()
    if(NOT DEFINED CMAKE_OBJDUMP)
        set(CMAKE_OBJDUMP "${TOOLCHAIN_BIN_PATH}/llvm-objdump${HOST_SYSTEM_EXE_SUFFIX}" CACHE FILEPATH "objdump")
    endif()
    if(NOT DEFINED CMAKE_STRIP)
        set(CMAKE_STRIP "${TOOLCHAIN_BIN_PATH}/llvm-strip${HOST_SYSTEM_EXE_SUFFIX}" CACHE FILEPATH "strip")
    endif()
    if(NOT DEFINED CMAKE_LINKER)
        set(CMAKE_LINKER "${TOOLCHAIN_BIN_PATH}/ld.lld${HOST_SYSTEM_EXE_SUFFIX}" CACHE FILEPATH "linker")
    endif()

    string(APPEND CMAKE_C_FLAGS " -fPIC ${VCPKG_C_FLAGS} ")
    string(APPEND CMAKE_CXX_FLAGS " -fPIC ${VCPKG_CXX_FLAGS} ")
    string(APPEND CMAKE_ASM_FLAGS " -fPIC ${VCPKG_C_FLAGS} ")
    string(APPEND CMAKE_C_FLAGS_DEBUG " ${VCPKG_C_FLAGS_DEBUG} ")
    string(APPEND CMAKE_CXX_FLAGS_DEBUG " ${VCPKG_CXX_FLAGS_DEBUG} ")
    string(APPEND CMAKE_ASM_FLAGS_DEBUG " ${VCPKG_C_FLAGS_DEBUG} ")
    string(APPEND CMAKE_C_FLAGS_RELEASE " ${VCPKG_C_FLAGS_RELEASE} ")
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " ${VCPKG_CXX_FLAGS_RELEASE} ")
    string(APPEND CMAKE_ASM_FLAGS_RELEASE " ${VCPKG_C_FLAGS_RELEASE} ")

    string(APPEND CMAKE_MODULE_LINKER_FLAGS " ${VCPKG_LINKER_FLAGS} ")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS " ${VCPKG_LINKER_FLAGS} ")
    string(APPEND CMAKE_EXE_LINKER_FLAGS " ${VCPKG_LINKER_FLAGS} ")
    string(APPEND CMAKE_MODULE_LINKER_FLAGS_DEBUG " ${VCPKG_LINKER_FLAGS_DEBUG} ")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS_DEBUG " ${VCPKG_LINKER_FLAGS_DEBUG} ")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_DEBUG " ${VCPKG_LINKER_FLAGS_DEBUG} ")
    string(APPEND CMAKE_MODULE_LINKER_FLAGS_RELEASE " ${VCPKG_LINKER_FLAGS_RELEASE} ")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS_RELEASE " ${VCPKG_LINKER_FLAGS_RELEASE} ")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " ${VCPKG_LINKER_FLAGS_RELEASE} ")
endif()
