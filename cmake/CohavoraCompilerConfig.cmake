# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# Cohavora Compiler Configuration Module
# Aligned with OBS Studio (cmake/windows/compilerconfig.cmake)
# Manages platform- and toolchain-specific compiler flags.

option(COHAVORA_ENABLE_LTO "Enable Release-mode LTO/ThinLTO and dead-code stripping" ON)
option(COHAVORA_PGO_GENERATE "Build with Profile-Guided Optimization instrumentation" OFF)
option(COHAVORA_PGO_USE "Build using collected Profile-Guided Optimization profiles" OFF)
set(COHAVORA_PGO_PROFILE_DIR "" CACHE PATH "Directory storing PGO profile data")
option(COHAVORA_ENABLE_MIMALLOC "Enable static mimalloc global allocator and teardown trimming" ON)
option(COHAVORA_ENABLE_BINARY_HARDENING "Enable stack protection, ASLR, DEP/NX, CFG/CET, FORTIFY_SOURCE, and RELRO binary hardening" ON)

if(COHAVORA_PGO_GENERATE AND COHAVORA_PGO_USE)
    message(FATAL_ERROR "COHAVORA_PGO_GENERATE and COHAVORA_PGO_USE cannot be enabled simultaneously.")
endif()

if(MSVC)
    # Enable MSVC multi-processor compilation (/MP) across all translation units.
    # Matches OBS Studio's _obs_msvc_c_options and _obs_msvc_cpp_options.
    set(_cohavora_msvc_c_options /MP)
    set(_cohavora_msvc_cpp_options /MP)

    add_compile_options(
        "$<$<COMPILE_LANG_AND_ID:C,MSVC>:${_cohavora_msvc_c_options}>"
        "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:${_cohavora_msvc_cpp_options}>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:RelWithDebInfo,Release>>:/Gw;/Gy;/Zc:inline>"
    )
    if(COHAVORA_ENABLE_BINARY_HARDENING)
        add_compile_options(
            "$<$<COMPILE_LANGUAGE:C,CXX>:/GS>"
            "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:RelWithDebInfo,Release>>:/guard:cf>"
        )
        add_link_options(
            /DYNAMICBASE
            /HIGHENTROPYVA
            /NXCOMPAT
            "$<$<CONFIG:RelWithDebInfo,Release>:/INCREMENTAL:NO>"
            "$<$<CONFIG:RelWithDebInfo,Release>:/GUARD:CF>"
            "$<$<CONFIG:RelWithDebInfo,Release>:/CETCOMPAT>"
        )
    endif()
    if(COHAVORA_PGO_GENERATE)
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:/GL>")
        add_link_options(
            "$<$<CONFIG:Release>:/LTCG:PGINSTRUMENT>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
        )
    elseif(COHAVORA_PGO_USE)
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:/GL>")
        add_link_options(
            "$<$<CONFIG:Release>:/LTCG:PGOPTIMIZE>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
        )
    elseif(COHAVORA_ENABLE_LTO)
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:/GL>")
        add_link_options(
            "$<$<CONFIG:Release>:/LTCG>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
        )
    endif()
else()
    if(ANDROID)
        # NDK's android.toolchain.cmake injects -DANDROID, which collides with
        # livekit::proto::ClientInfo::ANDROID in generated livekit_models.pb.h.
        add_compile_options(-UANDROID)
    endif()
    add_compile_options(
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:RelWithDebInfo,Release>>:-ffunction-sections;-fdata-sections>"
    )
    if(COHAVORA_ENABLE_BINARY_HARDENING)
        set(CMAKE_POSITION_INDEPENDENT_CODE ON)
        add_compile_options(
            "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-protector-strong>"
            "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:RelWithDebInfo,Release>>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=2>"
        )
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "OHOS")
            add_link_options(-Wl,-z,relro,-z,now -Wl,-z,noexecstack)
        endif()
    endif()
    if(COHAVORA_ENABLE_LTO)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-flto=thin>")
            add_link_options("$<$<CONFIG:Release>:-flto=thin>")
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-flto=auto>")
            add_link_options("$<$<CONFIG:Release>:-flto=auto>")
        endif()
        if(APPLE)
            add_link_options("$<$<CONFIG:Release>:-Wl,-dead_strip>")
        else()
            add_link_options("$<$<CONFIG:Release>:-Wl,--gc-sections>")
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "OHOS")
                add_link_options("$<$<AND:$<CONFIG:Release>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,SHARED_LIBRARY>>:-Wl,-Bsymbolic-functions>")
            endif()
        endif()
    endif()
    if(COHAVORA_PGO_GENERATE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        if(COHAVORA_PGO_PROFILE_DIR)
            add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-fprofile-generate=${COHAVORA_PGO_PROFILE_DIR}>")
            add_link_options("$<$<CONFIG:Release>:-fprofile-generate=${COHAVORA_PGO_PROFILE_DIR}>")
        else()
            add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-fprofile-generate>")
            add_link_options("$<$<CONFIG:Release>:-fprofile-generate>")
        endif()
    elseif(COHAVORA_PGO_USE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        if(NOT COHAVORA_PGO_PROFILE_DIR)
            message(FATAL_ERROR "COHAVORA_PGO_USE requires COHAVORA_PGO_PROFILE_DIR when building with Clang.")
        endif()
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-fprofile-use=${COHAVORA_PGO_PROFILE_DIR}>")
        add_link_options("$<$<CONFIG:Release>:-fprofile-use=${COHAVORA_PGO_PROFILE_DIR}>")
    endif()
endif()
