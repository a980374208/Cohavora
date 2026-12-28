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
option(COHAVORA_LINUX_PACK_RELR
    "Enable Linux DT_RELR relative relocation packing (requires glibc >= 2.36; OFF keeps Ubuntu 22.04 glibc 2.35 compatibility)"
    OFF)
option(COHAVORA_OPTIMIZE_COLD_PATHS_FOR_SIZE
    "Optimize non-DSP Release control, signaling, protobuf, and UI targets for binary size (-Oz/-Os or /Os /Ob1)"
    ON)

function(cohavora_optimize_target_for_size)
    if(NOT COHAVORA_OPTIMIZE_COLD_PATHS_FOR_SIZE)
        return()
    endif()
    set(_cohavora_msvc_size_opts "/Os")
    if(CMAKE_GENERATOR MATCHES "^Visual Studio")
        # MSBuild merges /Ob1 into <InlineFunctionExpansion> without D9025 noise;
        # command-line Ninja builds carry explicit /Ob2 in CMAKE_CXX_FLAGS_RELEASE.
        list(APPEND _cohavora_msvc_size_opts "/Ob1")
    endif()
    foreach(_cohavora_sz_target IN LISTS ARGN)
        if(NOT TARGET ${_cohavora_sz_target})
            message(FATAL_ERROR "cohavora_optimize_target_for_size: unknown target '${_cohavora_sz_target}'")
        endif()
        if(MSVC)
            target_compile_options(${_cohavora_sz_target} PRIVATE
                "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:${_cohavora_msvc_size_opts}>")
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${_cohavora_sz_target} PRIVATE
                "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-Oz>")
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${_cohavora_sz_target} PRIVATE
                "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-Os>")
        endif()
    endforeach()
endfunction()

function(cohavora_optimize_sources_for_size target)
    if(NOT COHAVORA_OPTIMIZE_COLD_PATHS_FOR_SIZE OR CMAKE_GENERATOR STREQUAL "Xcode")
        return()
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "cohavora_optimize_sources_for_size: unknown target '${target}'")
    endif()
    set(_cohavora_msvc_size_opts "/Os")
    if(CMAKE_GENERATOR MATCHES "^Visual Studio")
        list(APPEND _cohavora_msvc_size_opts "/Ob1")
    endif()
    if(MSVC)
        set_property(SOURCE ${ARGN} TARGET_DIRECTORY ${target} APPEND PROPERTY
            COMPILE_OPTIONS "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:${_cohavora_msvc_size_opts}>")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set_property(SOURCE ${ARGN} TARGET_DIRECTORY ${target} APPEND PROPERTY
            COMPILE_OPTIONS "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-Oz>")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set_property(SOURCE ${ARGN} TARGET_DIRECTORY ${target} APPEND PROPERTY
            COMPILE_OPTIONS "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-Os>")
    endif()
endfunction()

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
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fvisibility=hidden>"
        "$<$<COMPILE_LANGUAGE:CXX>:-fvisibility-inlines-hidden>"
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
        # Keep minimal line-table DWARF (-g1) and a unique Build ID in unstripped
        # Release artifacts for symbol archiving; packaging strips them from ship binaries.
        add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CONFIG:Release>>:-g1>")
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
            add_link_options(
                "$<$<CONFIG:Release>:-Wl,--gc-sections>"
                "$<$<CONFIG:Release>:-Wl,--build-id=sha1>"
            )
            if(ANDROID)
                add_link_options("$<$<CONFIG:Release>:-Wl,--icf=safe>")
            elseif(CMAKE_SYSTEM_NAME STREQUAL "OHOS")
                # OHOS NDK crtn.o carries SHT_LLVM_ADDRSIG with sh_link=0, which fails under the
                # toolchain's -Wl,--fatal-warnings when --icf=safe is enabled.
            elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                include(CheckLinkerFlag)
                check_linker_flag(CXX "-Wl,--icf=safe" COHAVORA_LINKER_HAS_ICF_SAFE)
                if(COHAVORA_LINKER_HAS_ICF_SAFE)
                    add_link_options("$<$<CONFIG:Release>:-Wl,--icf=safe>")
                endif()
                if(COHAVORA_LINUX_PACK_RELR)
                    # Ubuntu 22.04's binutils 2.38 accepts -z pack-relative-relocs
                    # and emits GLIBC_ABI_DT_RELR, which glibc 2.35 rejects at load time.
                    check_linker_flag(CXX "-Wl,-z,pack-relative-relocs" COHAVORA_LINKER_HAS_PACK_RELATIVE_RELOCS)
                    if(COHAVORA_LINKER_HAS_PACK_RELATIVE_RELOCS)
                        add_link_options("$<$<CONFIG:Release>:-Wl,-z,pack-relative-relocs>")
                    else()
                        check_linker_flag(CXX "-Wl,--pack-dyn-relocs=relr" COHAVORA_LINKER_HAS_PACK_DYN_RELOCS_RELR)
                        if(COHAVORA_LINKER_HAS_PACK_DYN_RELOCS_RELR)
                            add_link_options("$<$<CONFIG:Release>:-Wl,--pack-dyn-relocs=relr>")
                        endif()
                    endif()
                endif()
            endif()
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
