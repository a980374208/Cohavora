# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# Pure C++20/C11 cross-platform media plugin host, pack verifier/manager,
# audio/video effect controllers, 1-Euro & face-mesh solver, and platform
# GPU/inference backends. Zero Qt dependencies across all 6 platforms.
add_library(cohavora_plugins STATIC
    ${PROJECT_SOURCE_DIR}/src/plugin/api/cohavora_plugin_api.h
    ${PROJECT_SOURCE_DIR}/src/plugin/api/cohavora_audio_effect_api.h
    ${PROJECT_SOURCE_DIR}/src/plugin/api/cohavora_video_effect_api.h
    ${PROJECT_SOURCE_DIR}/src/plugin/plugin_host.h
    ${PROJECT_SOURCE_DIR}/src/plugin/plugin_host.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/plugin_safe_mode.h
    ${PROJECT_SOURCE_DIR}/src/plugin/plugin_safe_mode.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/pack/model_pack_verifier.h
    ${PROJECT_SOURCE_DIR}/src/plugin/pack/model_pack_verifier.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/pack/model_pack_manager.h
    ${PROJECT_SOURCE_DIR}/src/plugin/pack/model_pack_manager.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/builtin_audio_denoise_plugin.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/builtin_audio_denoise_plugin.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/builtin_video_effect_assets.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/builtin_video_effect_assets.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/one_euro_filter.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/face_reshape_mesh_solver.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/face_reshape_mesh_solver.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_controller.h
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_controller.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_pipeline.h
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_pipeline.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_simd_avx2.h
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_simd_avx2.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/cpu_simd_dispatch.h
    ${PROJECT_SOURCE_DIR}/src/plugin/inference/inference_backend.h
)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|x64|X64)$" OR (WIN32 AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "ARM"))
    if(MSVC)
        set_source_files_properties(
            ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_simd_avx2.cpp
            PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        set_source_files_properties(
            ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_simd_avx2.cpp
            PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
endif()

target_include_directories(cohavora_plugins PUBLIC
    "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(cohavora_plugins PRIVATE
    cohavora_business_core
    cohavora_fast_json
    cohavora_pffft_runtime
    cohavora_mimalloc_runtime
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    ZLIB::ZLIB
)

if(WIN32)
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_win.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/ort_inference_backend.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/win/shared_d3d11_device_manager.h
        ${PROJECT_SOURCE_DIR}/src/platform/win/shared_d3d11_device_manager.cpp
    )
    target_link_libraries(cohavora_plugins PRIVATE d3d11 dxgi winhttp)
    if(NOT COHAVORA_BUILD_KERNEL_ONLY)
        # Locate Windows SDK fxc.exe for build-time /O3 shader precompilation.
        set(_COHAVORA_FXC_HINTS)
        if(DEFINED ENV{WindowsSdkDir})
            file(GLOB _SDK_FXC_CANDIDATES
                "$ENV{WindowsSdkDir}/bin/*/x64"
                "$ENV{WindowsSdkDir}/bin/x64")
            list(SORT _SDK_FXC_CANDIDATES ORDER DESCENDING)
            list(APPEND _COHAVORA_FXC_HINTS ${_SDK_FXC_CANDIDATES})
        endif()
        file(GLOB _WIN10_FXC_CANDIDATES
            "C:/Program Files (x86)/Windows Kits/10/bin/*/x64"
            "C:/Program Files/Windows Kits/10/bin/*/x64")
        list(SORT _WIN10_FXC_CANDIDATES ORDER DESCENDING)
        list(APPEND _COHAVORA_FXC_HINTS ${_WIN10_FXC_CANDIDATES})

        find_program(COHAVORA_FXC_EXECUTABLE
            NAMES fxc fxc.exe
            HINTS ${_COHAVORA_FXC_HINTS}
            REQUIRED)

        set(_DX11_SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/dx11_effect_shaders_bc")
        set(_DX11_SHADER_UMBRELLA "${_DX11_SHADER_GEN_DIR}/dx11_effect_shaders_bc.h")
        set(_DX11_HLSL_SRC "${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_shaders.hlsl")

        add_custom_command(
            OUTPUT "${_DX11_SHADER_UMBRELLA}"
            COMMAND "${CMAKE_COMMAND}"
                "-DFXC_EXECUTABLE=${COHAVORA_FXC_EXECUTABLE}"
                "-DHLSL_SOURCE=${_DX11_HLSL_SRC}"
                "-DOUTPUT_DIR=${_DX11_SHADER_GEN_DIR}"
                "-DUMBRELLA_HEADER=${_DX11_SHADER_UMBRELLA}"
                -P "${PROJECT_SOURCE_DIR}/cmake/CompileDx11Shaders.cmake"
            DEPENDS
                "${_DX11_HLSL_SRC}"
                "${PROJECT_SOURCE_DIR}/cmake/CompileDx11Shaders.cmake"
            COMMENT "Precompiling DX11 effect HLSL shaders with fxc /O3"
            VERBATIM
        )

        target_sources(cohavora_plugins PRIVATE
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_renderer.h
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_renderer.cpp
            ${_DX11_HLSL_SRC}
            ${_DX11_SHADER_UMBRELLA}
        )
        set_source_files_properties(
            ${_DX11_HLSL_SRC}
            PROPERTIES HEADER_FILE_ONLY TRUE
        )
        target_include_directories(cohavora_plugins PRIVATE "${_DX11_SHADER_GEN_DIR}")
    endif()
elseif(UNIX AND NOT APPLE AND NOT ANDROID AND NOT COHAVORA_IS_OHOS)
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_posix.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/ort_inference_backend.cpp
    )
    if(NOT COHAVORA_BUILD_KERNEL_ONLY)
        target_sources(cohavora_plugins PRIVATE
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gl_desktop_effect_renderer.h
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gl_desktop_effect_renderer.cpp
        )
    endif()
    target_link_libraries(cohavora_plugins PRIVATE ${CMAKE_DL_LIBS})
elseif(ANDROID)
    find_library(COHAVORA_PLUGINS_ANDROID_LIB android REQUIRED)
    find_library(COHAVORA_PLUGINS_ANDROID_LOG log REQUIRED)
    find_library(COHAVORA_PLUGINS_ANDROID_EGL EGL REQUIRED)
    find_library(COHAVORA_PLUGINS_ANDROID_GLES NAMES GLESv3 GLESv2 REQUIRED)
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_posix.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/android_inference_backend.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_effect_renderer.h
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_effect_renderer.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_surface_bridge_android.cpp
    )
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/android_inference_backend.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_surface_bridge_android.cpp
        PROPERTIES COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__
    )
    target_link_libraries(cohavora_plugins PRIVATE
        ${CMAKE_DL_LIBS}
        "${COHAVORA_PLUGINS_ANDROID_LIB}"
        "${COHAVORA_PLUGINS_ANDROID_LOG}"
        "${COHAVORA_PLUGINS_ANDROID_EGL}"
        "${COHAVORA_PLUGINS_ANDROID_GLES}"
    )
elseif(COHAVORA_IS_OHOS)
    find_library(COHAVORA_PLUGINS_OHOS_EGL EGL REQUIRED)
    find_library(COHAVORA_PLUGINS_OHOS_GLES3 GLESv3 REQUIRED)
    find_library(COHAVORA_PLUGINS_OHOS_NATIVE_BUFFER native_buffer REQUIRED)
    find_library(COHAVORA_PLUGINS_OHOS_NATIVE_FENCE native_fence REQUIRED)
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_posix.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/ohos_mslite_inference_backend.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_effect_renderer.h
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_effect_renderer.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_surface_bridge_ohos.cpp
    )
    target_link_libraries(cohavora_plugins PRIVATE
        ${CMAKE_DL_LIBS}
        "${COHAVORA_PLUGINS_OHOS_EGL}"
        "${COHAVORA_PLUGINS_OHOS_GLES3}"
        "${COHAVORA_PLUGINS_OHOS_NATIVE_BUFFER}"
        "${COHAVORA_PLUGINS_OHOS_NATIVE_FENCE}"
    )
elseif(APPLE)
    set(_METAL_SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(_METAL_SHADER_INC "${_METAL_SHADER_GEN_DIR}/metal_effect_shaders_msl.inc")
    set(_METAL_SHADER_SRC "${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_shaders.metal")

    add_custom_command(
        OUTPUT "${_METAL_SHADER_INC}"
        COMMAND "${CMAKE_COMMAND}"
            "-DMETAL_SOURCE=${_METAL_SHADER_SRC}"
            "-DOUTPUT_INC=${_METAL_SHADER_INC}"
            -P "${PROJECT_SOURCE_DIR}/cmake/GenerateMetalShaderInc.cmake"
        DEPENDS
            "${_METAL_SHADER_SRC}"
            "${PROJECT_SOURCE_DIR}/cmake/GenerateMetalShaderInc.cmake"
        COMMENT "Generating single-source Metal shader include from metal_effect_shaders.metal"
        VERBATIM
    )

    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_posix.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/builtin/builtin_video_effect_assets_mac.mm
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/coreml_inference_backend.h
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/coreml_inference_backend.mm
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_renderer.h
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_renderer.mm
        ${_METAL_SHADER_SRC}
        ${_METAL_SHADER_INC}
    )
    set_source_files_properties(
        ${_METAL_SHADER_SRC}
        PROPERTIES HEADER_FILE_ONLY TRUE
    )
    target_include_directories(cohavora_plugins PRIVATE "${_METAL_SHADER_GEN_DIR}")
    target_link_libraries(cohavora_plugins PRIVATE
        ${CMAKE_DL_LIBS}
        "-framework Foundation"
        "-framework Metal"
        "-framework CoreML"
        "-framework CoreVideo"
    )
endif()

set_target_properties(cohavora_plugins PROPERTIES
    AUTOMOC OFF
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "plugin"
)

if(MSVC)
    target_compile_options(cohavora_plugins PRIVATE /utf-8)
    target_compile_definitions(cohavora_plugins PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
