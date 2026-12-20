# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20)

project(CohavoraThemeDesignerWasm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(COHAVORA_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

option(COHAVORA_WASM_ALLOW_FETCH_JSON
    "Allow FetchContent download of nlohmann_json when not found locally" OFF)
option(COHAVORA_WASM_STAGE_TO_WEB
    "Copy cohavora_effects.js/.wasm next to web/theme_designer/index.html after build" ON)

set(COHAVORA_FX_SOURCES
    "${COHAVORA_ROOT}/src/visual_effects/effect.cpp"
    "${COHAVORA_ROOT}/src/visual_effects/theme_package.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/wasm_bridge.cpp"
)

add_executable(cohavora_effects ${COHAVORA_FX_SOURCES})
include(SyncTheme.cmake)
cohavora_sync_web_theme(cohavora_effects)
set_target_properties(cohavora_effects PROPERTIES OUTPUT_NAME "cohavora_effects")

target_include_directories(cohavora_effects PRIVATE
    "${COHAVORA_ROOT}"
    "${COHAVORA_ROOT}/src/visual_effects"
)

# --- Locate nlohmann/json.hpp (header-only) ---
find_package(nlohmann_json CONFIG QUIET)
if(TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(cohavora_effects PRIVATE nlohmann_json::nlohmann_json)
else()
    find_path(NLOHMANN_JSON_INCLUDE_DIR
        NAMES nlohmann/json.hpp
        HINTS
            "${COHAVORA_ROOT}/deps/vcpkg_installed/x64-windows-static/include"
            "${COHAVORA_ROOT}/deps/vcpkg_installed/x64-linux/include"
            "${COHAVORA_ROOT}/build/vcpkg_installed/x64-windows-static/include"
            "${COHAVORA_ROOT}/out/build/kernel-android-arm64/vcpkg_installed/arm64-android/include"
    )
    if(NLOHMANN_JSON_INCLUDE_DIR)
        target_include_directories(cohavora_effects PRIVATE "${NLOHMANN_JSON_INCLUDE_DIR}")
    elseif(COHAVORA_WASM_ALLOW_FETCH_JSON)
        include(FetchContent)
        FetchContent_Declare(
            nlohmann_json
            URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp
            DOWNLOAD_NO_EXTRACT TRUE
        )
        FetchContent_MakeAvailable(nlohmann_json)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/_deps/nlohmann_include/nlohmann")
        file(COPY_FILE
            "${nlohmann_json_SOURCE_DIR}/json.hpp"
            "${CMAKE_CURRENT_BINARY_DIR}/_deps/nlohmann_include/nlohmann/json.hpp"
            ONLY_IF_DIFFERENT
        )
        target_include_directories(cohavora_effects PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/_deps/nlohmann_include")
    else()
        message(FATAL_ERROR
            "nlohmann/json.hpp not found. Pass -DNLOHMANN_JSON_INCLUDE_DIR=<include-dir>, "
            "configure with a vcpkg toolchain, or enable -DCOHAVORA_WASM_ALLOW_FETCH_JSON=ON.")
    endif()
endif()

# --- Optional WebP support (browser Canvas provides WebP encode/decode natively) ---
find_package(WebP CONFIG QUIET)
if(TARGET WebP::webp)
    target_link_libraries(cohavora_effects PRIVATE WebP::webp)
    target_compile_definitions(cohavora_effects PRIVATE COHAVORA_FX_HAS_WEBP=1)
else()
    target_compile_definitions(cohavora_effects PRIVATE COHAVORA_FX_HAS_WEBP=0)
endif()

if(EMSCRIPTEN)
    target_compile_definitions(cohavora_effects PRIVATE COHAVORA_FX_HAS_ZLIB=1)
    target_compile_options(cohavora_effects PRIVATE -O2 -sUSE_ZLIB=1)

    set(COHAVORA_WASM_EXPORTS
        "_malloc"
        "_free"
        "_cohavora_fx_wasm_version"
        "_cohavora_fx_validate_zip"
        "_cohavora_fx_validate_share_code"
        "_cohavora_fx_validate_json"
        "_cohavora_fx_encode_share_code_from_json"
        "_cohavora_fx_decode_share_code_info"
        "_cohavora_fx_compute_luminance_rgba"
        "_cohavora_fx_scene_profile"
        "_cohavora_fx_frame_fps"
        "_cohavora_fx_motion_create"
        "_cohavora_fx_motion_destroy"
        "_cohavora_fx_motion_configure"
        "_cohavora_fx_motion_point"
        "_cohavora_fx_motion_advance"
        "_cohavora_fx_motion_read_state"
        "_cohavora_fx_canvas_attach"
        "_cohavora_fx_canvas_set_json"
        "_cohavora_fx_canvas_render"
        "_cohavora_fx_canvas_detach"
    )
    string(JOIN "," COHAVORA_WASM_EXPORTS_JOINED ${COHAVORA_WASM_EXPORTS})

    set(COHAVORA_WASM_RUNTIME_METHODS
        "ccall"
        "cwrap"
        "UTF8ToString"
        "stringToUTF8"
        "lengthBytesUTF8"
        "HEAPU8"
        "HEAPF32"
    )
    string(JOIN "," COHAVORA_WASM_RUNTIME_JOINED ${COHAVORA_WASM_RUNTIME_METHODS})

    target_link_options(cohavora_effects PRIVATE
        -O2
        -sUSE_ZLIB=1
        -sWASM=1
        -sMODULARIZE=1
        -sEXPORT_NAME=CohavoraEffectsModule
        -sALLOW_MEMORY_GROWTH=1
        -sMAXIMUM_MEMORY=134217728
        -sUSE_WEBGL2=1
        -sFULL_ES2=1
        -sENVIRONMENT=web,worker,node
        "-sEXPORTED_FUNCTIONS=[${COHAVORA_WASM_EXPORTS_JOINED}]"
        "-sEXPORTED_RUNTIME_METHODS=[${COHAVORA_WASM_RUNTIME_JOINED}]"
    )

    if(COHAVORA_WASM_STAGE_TO_WEB)
        add_custom_command(TARGET cohavora_effects POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE_DIR:cohavora_effects>/cohavora_effects.js"
                "${CMAKE_CURRENT_LIST_DIR}/cohavora_effects.js"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE_DIR:cohavora_effects>/cohavora_effects.wasm"
                "${CMAKE_CURRENT_LIST_DIR}/cohavora_effects.wasm"
            COMMENT "Staging cohavora_effects.js/.wasm into web/theme_designer/"
        )
    endif()
else()
    find_package(ZLIB QUIET)
    if(TARGET ZLIB::ZLIB)
        target_link_libraries(cohavora_effects PRIVATE ZLIB::ZLIB)
        target_compile_definitions(cohavora_effects PRIVATE COHAVORA_FX_HAS_ZLIB=1)
    else()
        target_compile_definitions(cohavora_effects PRIVATE COHAVORA_FX_HAS_ZLIB=0)
    endif()
endif()
