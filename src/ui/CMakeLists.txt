# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

cohavora_group_qt_generated_sources()

set(LIVEKIT_PROJECT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../..")
set(CMAKE_AUTOMOC ON)

add_library(cohavora_share_overlay_platform STATIC
    ../platform/share_overlay_support.h)
if(WIN32)
    target_sources(cohavora_share_overlay_platform PRIVATE
        ../platform/win/share_overlay_support.cpp)
    target_link_libraries(cohavora_share_overlay_platform PRIVATE user32 gdi32 dwmapi)
else()
    target_sources(cohavora_share_overlay_platform PRIVATE
        ../platform/linux/share_overlay_support.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(cohavora_share_overlay_platform PRIVATE ${CMAKE_DL_LIBS})
    endif()
endif()
target_include_directories(cohavora_share_overlay_platform PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_share_overlay_platform PUBLIC ${COHAVORA_QT_NS}::Gui)
set_target_properties(cohavora_share_overlay_platform PROPERTIES AUTOMOC OFF FOLDER "platform")
if(MSVC)
    target_compile_options(cohavora_share_overlay_platform PRIVATE /utf-8)
endif()

add_library(cohavora_desktop_shell_platform STATIC
    ../platform/screen_lock_monitor.h
    ../platform/camera_device_monitor.h
    ../platform/system_power_monitor.h
    ../platform/desktop_notification.h
    ../platform/os_network_monitor.h
    ../platform/uia_window_cleanup.h
    ../platform/global_ptt_monitor.h
    ../platform/game_overlay_support.h)
if(WIN32)
    target_sources(cohavora_desktop_shell_platform PRIVATE
        ../platform/win/screen_lock_monitor_win.cpp
        ../platform/win/camera_device_monitor_win.cpp
        ../platform/win/system_power_monitor_win.cpp
        ../platform/win/desktop_notification_win.cpp
        ../platform/win/os_network_monitor_win.cpp
        ../platform/win/uia_window_cleanup_win.cpp
        ../platform/win/global_ptt_monitor_win.cpp
        ../platform/win/game_overlay_support_win.cpp)
    target_link_libraries(cohavora_desktop_shell_platform PRIVATE
        user32 wtsapi32 iphlpapi ${COHAVORA_QT_NS}::Gui ${COHAVORA_QT_NS}::Widgets)
    if(COHAVORA_QT_NS STREQUAL "Qt6")
        target_link_libraries(cohavora_desktop_shell_platform PRIVATE Qt6::CorePrivate)
    endif()
elseif(APPLE)
    target_sources(cohavora_desktop_shell_platform PRIVATE
        ../platform/mac/global_ptt_monitor_mac.mm
        ../platform/mac/game_overlay_support_mac.mm)
    target_link_libraries(cohavora_desktop_shell_platform PRIVATE
        ${COHAVORA_QT_NS}::Gui ${COHAVORA_QT_NS}::Widgets
        "-framework AppKit" "-framework ApplicationServices" "-framework CoreFoundation")
else()
    target_sources(cohavora_desktop_shell_platform PRIVATE
        ../platform/linux/screen_lock_monitor_linux.cpp
        ../platform/linux/camera_device_monitor_linux.cpp
        ../platform/linux/system_power_monitor_linux.cpp
        ../platform/linux/desktop_notification_linux.cpp
        ../platform/linux/os_network_monitor_linux.cpp
        ../platform/linux/global_ptt_monitor_linux.cpp
        ../platform/linux/game_overlay_support_linux.cpp)
    target_link_libraries(cohavora_desktop_shell_platform PRIVATE
        ${COHAVORA_QT_NS}::DBus ${COHAVORA_QT_NS}::Gui ${COHAVORA_QT_NS}::Widgets ${CMAKE_DL_LIBS})
    if(COHAVORA_QT_NS STREQUAL "Qt5" AND TARGET Qt5::GuiPrivate)
        target_link_libraries(cohavora_desktop_shell_platform PRIVATE Qt5::GuiPrivate)
    endif()
endif()
target_include_directories(cohavora_desktop_shell_platform PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_desktop_shell_platform PUBLIC ${COHAVORA_QT_NS}::Core)
set_target_properties(cohavora_desktop_shell_platform PROPERTIES AUTOMOC ON FOLDER "platform")
if(MSVC)
    target_compile_options(cohavora_desktop_shell_platform PRIVATE /utf-8)
endif()
cohavora_optimize_target_for_size(
    cohavora_share_overlay_platform
    cohavora_desktop_shell_platform)

if(UNIX AND NOT APPLE AND NOT COHAVORA_LINUX_PRODUCT_UI)
    cohavora_qt_add_resources(cohavora_ui_theme_resources app_theme.qrc)
    add_library(cohavora_ui_theme OBJECT
        app_theme.cpp app_theme.h
        frameless_dialog_frame.h
        linux/frameless_dialog_frame_linux.cpp
        linux_system_theme.cpp linux_system_theme.h
        ${cohavora_ui_theme_resources})
    target_include_directories(cohavora_ui_theme PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
    target_link_libraries(cohavora_ui_theme PUBLIC cohavora_share_overlay_platform)
    target_link_libraries(cohavora_ui_theme PRIVATE
        ${COHAVORA_QT_NS}::Core ${COHAVORA_QT_NS}::Gui ${COHAVORA_QT_NS}::Widgets ${COHAVORA_QT_NS}::DBus)
    if(COHAVORA_QT_NS STREQUAL "Qt6")
        qt_import_plugins(cohavora_ui_theme
            EXCLUDE_BY_TYPE egldeviceintegrations
            EXCLUDE_BY_TYPE iconengines
            EXCLUDE_BY_TYPE imageformats
            EXCLUDE_BY_TYPE platforms
            EXCLUDE_BY_TYPE xcbglintegrations)
    else()
        qt5_import_plugins(cohavora_ui_theme
            EXCLUDE_BY_TYPE egldeviceintegrations
            EXCLUDE_BY_TYPE iconengines
            EXCLUDE_BY_TYPE imageformats
            EXCLUDE_BY_TYPE platforms
            EXCLUDE_BY_TYPE xcbglintegrations)
    endif()
    cohavora_optimize_target_for_size(cohavora_ui_theme)
    return()
endif()

add_subdirectory(tdesktop)
foreach(livekit_desktop_target IN ITEMS
        desktop_lz4
        desktop_lib_crl
        desktop_lib_base
        desktop_lib_ui)
    set_property(TARGET ${livekit_desktop_target} PROPERTY FOLDER "desktop")
endforeach()

cohavora_qt_add_resources(cohavora_ui_theme_resources app_theme.qrc)
set(cohavora_ui_qsb_resources)
if(COHAVORA_QT_NS STREQUAL "Qt6")
    find_program(COHAVORA_QSB_EXECUTABLE NAMES qsb PATHS "${QT_PATH}/bin" NO_DEFAULT_PATH REQUIRED)
    set(cohavora_qsb_src_dir "${LIVEKIT_PROJECT_SOURCE_DIR}/src/visual_effects/qsb")
    set(cohavora_qsb_bin_dir "${CMAKE_CURRENT_BINARY_DIR}/qsb_shaders")
    set(cohavora_qsb_command "${COHAVORA_QSB_EXECUTABLE}")
    set(cohavora_qsb_tools "${COHAVORA_QSB_EXECUTABLE}")
    if(WIN32 AND COHAVORA_FXC_EXECUTABLE)
        # Bake DXBC so QRhi does not compile HLSL on the GUI thread at first paint.
        # Use a separate output path to invalidate existing source-only packs.
        set(cohavora_qsb_bin_dir "${CMAKE_CURRENT_BINARY_DIR}/qsb_shaders_dxbc")
        get_filename_component(cohavora_fxc_dir "${COHAVORA_FXC_EXECUTABLE}" DIRECTORY)
        set(cohavora_qsb_command "${CMAKE_COMMAND}" -E env
            --modify "PATH=path_list_prepend:${cohavora_fxc_dir}" --
            "${COHAVORA_QSB_EXECUTABLE}" --fxc)
        list(APPEND cohavora_qsb_tools "${COHAVORA_FXC_EXECUTABLE}")
    endif()
    set(cohavora_qsb_files
        effect_core.vert
        effect_core.frag
        effect_custom_quad.vert
        effect_custom_quad.frag
        effect_custom_particle.vert
        effect_custom_particle.frag)
    set(cohavora_qsb_outputs)
    set(cohavora_qsb_qrc_entries "")
    foreach(qsb_name IN LISTS cohavora_qsb_files)
        set(qsb_in "${cohavora_qsb_src_dir}/${qsb_name}")
        set(qsb_out "${cohavora_qsb_bin_dir}/${qsb_name}.qsb")
        add_custom_command(
            OUTPUT "${qsb_out}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${cohavora_qsb_bin_dir}"
            COMMAND ${cohavora_qsb_command} --glsl "100es,120,150" --hlsl 50 --msl 12 -o "${qsb_out}" "${qsb_in}"
            DEPENDS "${qsb_in}" ${cohavora_qsb_tools}
            COMMENT "Compiling QRhi shader ${qsb_name} via qsb"
            VERBATIM)
        list(APPEND cohavora_qsb_outputs "${qsb_out}")
        string(APPEND cohavora_qsb_qrc_entries "    <file alias=\"${qsb_name}.qsb\">${qsb_out}</file>\n")
    endforeach()
    set(cohavora_qsb_qrc "${cohavora_qsb_bin_dir}/effect_qsb_shaders.qrc")
    file(CONFIGURE OUTPUT "${cohavora_qsb_qrc}"
        CONTENT "<RCC>\n  <qresource prefix=\"/cohavora/qsb\">\n${cohavora_qsb_qrc_entries}  </qresource>\n</RCC>\n"
        @ONLY
        NEWLINE_STYLE LF)
    cohavora_qt_add_resources(cohavora_ui_qsb_resources "${cohavora_qsb_qrc}")
    set_source_files_properties(${cohavora_ui_qsb_resources} PROPERTIES OBJECT_DEPENDS "${cohavora_qsb_outputs}")
endif()
add_library(cohavora_visual_effects STATIC
    ../visual_effects/effect.cpp
    ../visual_effects/effect.h
    ../visual_effects/theme_package.cpp
    ../visual_effects/theme_package.h)
target_include_directories(cohavora_visual_effects PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_visual_effects PRIVATE
    nlohmann_json::nlohmann_json
    ZLIB::ZLIB
    WebP::webp)
target_compile_definitions(cohavora_visual_effects PUBLIC
    COHAVORA_FX_HAS_ZLIB=1
    COHAVORA_FX_HAS_WEBP=1)
if(MSVC)
    target_compile_options(cohavora_visual_effects PRIVATE /utf-8)
endif()
set_target_properties(cohavora_visual_effects PROPERTIES AUTOMOC OFF)
add_library(cohavora_ui_theme OBJECT
    effect_background.cpp
    effect_background.h
    app_icons.cpp
    app_icons.h
    app_theme.cpp
    app_theme.h
    frameless_dialog_frame.h
    style/design_tokens.cpp
    style/design_tokens.h
    style/style_primitives.cpp
    style/style_primitives.h
    style/style_animator.cpp
    style/style_animator.h
    style/cohavora_style.cpp
    style/cohavora_style.h
    window/app_surface_host.cpp
    window/app_surface_host.h
    window/app_dialog.cpp
    window/app_dialog.h
    ${cohavora_ui_theme_resources}
    ${cohavora_ui_qsb_resources})
target_include_directories(cohavora_ui_theme PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_ui_theme PUBLIC cohavora_share_overlay_platform cohavora_visual_effects)
target_link_libraries(cohavora_ui_theme PRIVATE
    ${COHAVORA_QT_NS}::Core
    ${COHAVORA_QT_NS}::Gui
    ${COHAVORA_QT_NS}::Widgets)
if(COHAVORA_QT_NS STREQUAL "Qt6")
    target_link_libraries(cohavora_ui_theme PRIVATE Qt6::GuiPrivate Qt6::OpenGL Qt6::OpenGLWidgets)
endif()
target_compile_definitions(cohavora_ui_theme PRIVATE COHAVORA_HAS_COHAVORA_STYLE=1)
set_target_properties(cohavora_ui_theme PROPERTIES AUTOMOC ON FOLDER "resources")
if(MSVC)
    target_compile_options(cohavora_ui_theme PRIVATE /utf-8)
endif()
if(WIN32)
    target_sources(cohavora_ui_theme PRIVATE
        win/frameless_dialog_frame_win.cpp)
    target_link_libraries(cohavora_ui_theme PUBLIC user32 dwmapi)
elseif(APPLE)
    target_sources(cohavora_ui_theme PRIVATE
        mac/frameless_dialog_frame_mac.cpp)
elseif(UNIX)
    # The Linux development sysroot may supply headers without system-wide
    # -dev packages, as it already does for the screencast dependencies.
    find_path(COHAVORA_WAYLAND_INCLUDE_DIR wayland-client-core.h
        HINTS ${COHAVORA_SCREENCAST_INCLUDE_DIRS} REQUIRED)
    if(COHAVORA_QT_NS STREQUAL "Qt5")
        find_package(Qt5XkbCommonSupport ${COHAVORA_QT_VERSION} EXACT CONFIG REQUIRED
            PATHS "${QT_ROOT}/lib/cmake/Qt5XkbCommonSupport" NO_DEFAULT_PATH)
        target_link_libraries(cohavora_ui_theme PRIVATE ${COHAVORA_QT_NS}::DBus
            Qt5::GuiPrivate Qt5::WaylandClientPrivate Qt5::XkbCommonSupportPrivate X11::xcb X11::xcb_shape)
    else()
        target_link_libraries(cohavora_ui_theme PRIVATE ${COHAVORA_QT_NS}::DBus
            ${COHAVORA_QT_NS}::GuiPrivate X11::xcb X11::xcb_shape)
        if(TARGET ${COHAVORA_QT_NS}::WaylandClientPrivate)
            target_link_libraries(cohavora_ui_theme PRIVATE ${COHAVORA_QT_NS}::WaylandClientPrivate)
        endif()
    endif()
    target_sources(cohavora_ui_theme PRIVATE
        linux/frameless_dialog_frame_linux.cpp
        linux_system_theme.cpp linux_system_theme.h
        linux_window_frame.cpp linux_window_frame.h
        linux_xcb_window_shadow.cpp linux_xcb_window_shadow.h)
    target_compile_definitions(cohavora_ui_theme PRIVATE COHAVORA_HAS_LINUX_WINDOW_FRAME=1)
    target_include_directories(cohavora_ui_theme SYSTEM PRIVATE ${COHAVORA_WAYLAND_INCLUDE_DIR})
    set_target_properties(cohavora_ui_theme PROPERTIES AUTOMOC ON)
endif()

include("${LIVEKIT_PROJECT_SOURCE_DIR}/cmake/UiTranslations.cmake")
livekit_add_ui_translations(cohavora_ui_translations
    SOURCE_ROOT "${LIVEKIT_PROJECT_SOURCE_DIR}")

add_library(cohavora_whiteboard_ui STATIC
    whiteboard/accessible_combo_box.cpp whiteboard/accessible_combo_box.h
    whiteboard/ink_color_picker.cpp whiteboard/ink_color_picker.h
    whiteboard/whiteboard_image_loader.cpp whiteboard/whiteboard_image_loader.h
    whiteboard/whiteboard_renderer.cpp whiteboard/whiteboard_renderer.h
    whiteboard/whiteboard_canvas.cpp whiteboard/whiteboard_canvas.h
    whiteboard/whiteboard_panel.cpp whiteboard/whiteboard_panel.h
    whiteboard/annotation_overlay_window.cpp whiteboard/annotation_overlay_window.h
    ../media/screen_binding.h
    ../platform/annotation_window_support.h)
if(WIN32)
    target_sources(cohavora_whiteboard_ui PRIVATE ../platform/win/annotation_window_support.cpp)
else()
    target_sources(cohavora_whiteboard_ui PRIVATE ../platform/linux/annotation_window_support.cpp)
endif()
target_include_directories(cohavora_whiteboard_ui PUBLIC "${LIVEKIT_PROJECT_SOURCE_DIR}")
target_link_libraries(cohavora_whiteboard_ui PUBLIC cohavora_whiteboard_model ${COHAVORA_QT_NS}::Core ${COHAVORA_QT_NS}::Gui ${COHAVORA_QT_NS}::Widgets)
set_target_properties(cohavora_whiteboard_ui PROPERTIES AUTOMOC ON FOLDER "whiteboard")
if(MSVC)
    target_compile_options(cohavora_whiteboard_ui PRIVATE /utf-8)
endif()
cohavora_optimize_target_for_size(
    cohavora_ui_theme
    cohavora_whiteboard_ui)
