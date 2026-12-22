# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

cohavora_group_qt_generated_sources()

add_library(cohavora_qt_video_render STATIC
    qt_cpu_video_renderer.h
    qt_cpu_video_renderer.cpp
    video_render_session.h
    video_render_session.cpp)
target_include_directories(cohavora_qt_video_render PUBLIC
    ${PROJECT_SOURCE_DIR}
    ${WEBRTC_ROOT}/include/third_party/libyuv/include)
target_link_libraries(cohavora_qt_video_render PUBLIC
    cohavora_core
    cohavora::qt_gui_runtime)
if(UNIX AND NOT APPLE AND COHAVORA_QT_NS STREQUAL "Qt5")
    qt5_import_plugins(cohavora_qt_video_render
        EXCLUDE_BY_TYPE egldeviceintegrations
        EXCLUDE_BY_TYPE iconengines
        EXCLUDE_BY_TYPE imageformats
        EXCLUDE_BY_TYPE platforms
        EXCLUDE_BY_TYPE xcbglintegrations)
endif()
set_target_properties(cohavora_qt_video_render PROPERTIES
    AUTOMOC OFF
    FOLDER "render")
if(MSVC)
    target_compile_options(cohavora_qt_video_render PRIVATE /utf-8)
endif()

option(COHAVORA_BUILTIN_RENDER_BACKENDS
    "Statically link DX11/OpenGL render backends into cohavora_app to avoid duplicate CRT copies"
    ON)

# Render backends keep the C ABI boundary whether statically linked into the
# executable or built as standalone override modules for tests and samples.
if(COHAVORA_BUILTIN_RENDER_BACKENDS)
    set(_cohavora_render_lib_type STATIC)
    set(_cohavora_render_mode_def LK_RENDER_MODULE_BUILD LK_RENDER_BUILTIN_BUILD)
else()
    set(_cohavora_render_lib_type MODULE)
    set(_cohavora_render_mode_def LK_RENDER_MODULE_BUILD)
endif()

if(WIN32)
    add_library(cohavora_render_dx11 ${_cohavora_render_lib_type}
        modules/dx11_backend.cpp
        ${PROJECT_SOURCE_DIR}/src/ui/dx11/dx11_renderer.cpp
        ${PROJECT_SOURCE_DIR}/src/ui/dx11/dx11_shader_bytecode.h)
    set_target_properties(cohavora_render_dx11 PROPERTIES AUTOMOC OFF
        PREFIX "" OUTPUT_NAME "cohavora-render-dx11" CXX_VISIBILITY_PRESET hidden)
    target_include_directories(cohavora_render_dx11 PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/src)
    target_compile_definitions(cohavora_render_dx11 PRIVATE ${_cohavora_render_mode_def})
    target_link_libraries(cohavora_render_dx11 PRIVATE d3d11 dxgi)
    if(MSVC)
        target_compile_options(cohavora_render_dx11 PRIVATE /utf-8)
    endif()
endif()

add_library(cohavora_render_opengl ${_cohavora_render_lib_type} modules/opengl_backend.cpp)
set_target_properties(cohavora_render_opengl PROPERTIES AUTOMOC OFF
    OUTPUT_NAME "cohavora-render-opengl" CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(APPLE AND NOT COHAVORA_BUILTIN_RENDER_BACKENDS)
    set_target_properties(cohavora_render_opengl PROPERTIES SUFFIX ".dylib")
endif()
target_include_directories(cohavora_render_opengl PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(cohavora_render_opengl PRIVATE ${_cohavora_render_mode_def})
if(MSVC)
    target_compile_options(cohavora_render_opengl PRIVATE /utf-8)
endif()

if(COHAVORA_BUILTIN_RENDER_BACKENDS)
    target_compile_definitions(cohavora_qt_video_render PUBLIC COHAVORA_HAS_BUILTIN_RENDER_BACKENDS=1)
    if(WIN32)
        target_link_libraries(cohavora_qt_video_render PRIVATE cohavora_render_dx11)
    endif()
    target_link_libraries(cohavora_qt_video_render PRIVATE cohavora_render_opengl)
endif()

function(livekit_deploy_renderer target)
    cmake_parse_arguments(PARSE_ARGV 1 renderer "" "GROUP;DESTINATION" "")
    if(NOT renderer_GROUP OR NOT renderer_DESTINATION)
        message(FATAL_ERROR
            "livekit_deploy_renderer(${target}) requires GROUP and DESTINATION")
    endif()
    if(COHAVORA_BUILTIN_RENDER_BACKENDS)
        return()
    endif()

    string(MAKE_C_IDENTIFIER "${renderer_GROUP}" renderer_group_id)
    foreach(backend dx11 opengl)
        if(TARGET cohavora_render_${backend})
            set(renderer_backend_target cohavora_render_${backend})
            set(renderer_deploy_target
                cohavora_deploy_renderer_${renderer_group_id}_${backend})

            if(NOT TARGET ${renderer_deploy_target})
                get_target_property(renderer_output_name
                    ${renderer_backend_target} OUTPUT_NAME)
                if(renderer_output_name MATCHES "-NOTFOUND$")
                    set(renderer_output_name "${renderer_backend_target}")
                endif()

                get_target_property(renderer_prefix
                    ${renderer_backend_target} PREFIX)
                if(renderer_prefix MATCHES "-NOTFOUND$")
                    set(renderer_prefix "${CMAKE_SHARED_MODULE_PREFIX}")
                endif()

                get_target_property(renderer_suffix
                    ${renderer_backend_target} SUFFIX)
                if(renderer_suffix MATCHES "-NOTFOUND$")
                    set(renderer_suffix "${CMAKE_SHARED_MODULE_SUFFIX}")
                endif()

                set(renderer_destination_dir
                    "${renderer_DESTINATION}/renderers")
                set(renderer_output
                    "${renderer_destination_dir}/${renderer_prefix}${renderer_output_name}${renderer_suffix}")
                add_custom_command(
                    OUTPUT "${renderer_output}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                        "${renderer_destination_dir}"
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "$<TARGET_FILE:${renderer_backend_target}>"
                        "${renderer_output}"
                    DEPENDS ${renderer_backend_target}
                    COMMENT "Deploying ${backend} renderer for ${renderer_GROUP}"
                    VERBATIM)
                add_custom_target(${renderer_deploy_target}
                    DEPENDS "${renderer_output}")
                set_target_properties(${renderer_deploy_target} PROPERTIES
                    FOLDER "render/deploy")
            endif()

            add_dependencies(${target} ${renderer_deploy_target})
        endif()
    endforeach()
endfunction()
