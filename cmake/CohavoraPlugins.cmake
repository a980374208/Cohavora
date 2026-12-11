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
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/one_euro_filter.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/face_reshape_mesh_solver.h
    ${PROJECT_SOURCE_DIR}/src/plugin/builtin/face_reshape_mesh_solver.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_controller.h
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_controller.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_pipeline.h
    ${PROJECT_SOURCE_DIR}/src/plugin/video/video_effect_pipeline.cpp
    ${PROJECT_SOURCE_DIR}/src/plugin/inference/inference_backend.h
)

target_include_directories(cohavora_plugins PUBLIC
    "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(cohavora_plugins PRIVATE
    cohavora_business_core
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    ZLIB::ZLIB
)

if(WIN32)
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_win.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/ort_inference_backend.cpp
    )
    if(NOT COHAVORA_BUILD_KERNEL_ONLY)
        target_sources(cohavora_plugins PRIVATE
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_renderer.h
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_renderer.cpp
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_shaders.hlsl
        )
        set_source_files_properties(
            ${PROJECT_SOURCE_DIR}/src/plugin/gpu/dx11_effect_shaders.hlsl
            PROPERTIES HEADER_FILE_ONLY TRUE
        )
        target_link_libraries(cohavora_plugins PRIVATE d3d11 dxgi)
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
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/gles3_surface_bridge_android.cpp
        PROPERTIES COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__
    )
    target_link_libraries(cohavora_plugins PRIVATE
        ${CMAKE_DL_LIBS}
        "${COHAVORA_PLUGINS_ANDROID_LIB}"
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
    target_sources(cohavora_plugins PRIVATE
        ${PROJECT_SOURCE_DIR}/src/plugin/plugin_library_loader_posix.cpp
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/coreml_inference_backend.h
        ${PROJECT_SOURCE_DIR}/src/plugin/inference/coreml_inference_backend.mm
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_renderer.h
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_renderer.mm
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_shaders.metal
    )
    set_source_files_properties(
        ${PROJECT_SOURCE_DIR}/src/plugin/gpu/metal_effect_shaders.metal
        PROPERTIES HEADER_FILE_ONLY TRUE
    )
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
