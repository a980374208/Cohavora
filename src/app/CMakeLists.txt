# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

cohavora_group_qt_generated_sources()

if(UNIX AND NOT APPLE AND NOT COHAVORA_LINUX_PRODUCT_UI)
    add_executable(cohavora_app
        linux_minimal_main.cpp
        ${PROJECT_SOURCE_DIR}/src/media/linux_camera_capture.cpp
        ${PROJECT_SOURCE_DIR}/src/media/linux_camera_capture.h)
    target_include_directories(cohavora_app BEFORE PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${WEBRTC_ROOT}/include/third_party/libyuv/include)
    target_link_libraries(cohavora_app PRIVATE
        cohavora_core
        cohavora_qt_video_render
        cohavora_ui_theme
        cohavora::qt_application_runtime)
    target_compile_definitions(cohavora_app PRIVATE
        COHAVORA_VERSION="${PROJECT_VERSION}")
    if(COHAVORA_ENABLE_DEBUG_OPTIONS)
        target_compile_definitions(cohavora_app PRIVATE
            "$<$<CONFIG:Release,MinSizeRel>:COHAVORA_ENABLE_DEBUG_OPTIONS=0>"
            "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:COHAVORA_ENABLE_DEBUG_OPTIONS=1>")
    else()
        target_compile_definitions(cohavora_app PRIVATE COHAVORA_ENABLE_DEBUG_OPTIONS=0)
    endif()
    set_target_properties(cohavora_app PROPERTIES
        AUTOMOC ON OUTPUT_NAME "Cohavora")
    if(COHAVORA_QT_NS STREQUAL "Qt6")
        qt_import_plugins(cohavora_app
            INCLUDE_BY_TYPE platforms
                Qt6::QXcbIntegrationPlugin Qt6::QOffscreenIntegrationPlugin
            INCLUDE_BY_TYPE imageformats
                Qt6::QJpegPlugin Qt6::QGifPlugin Qt6::QICOPlugin
                Qt6::QWebpPlugin Qt6::QSvgPlugin
            INCLUDE_BY_TYPE iconengines Qt6::QSvgIconPlugin
            INCLUDE_BY_TYPE tls Qt6::QTlsBackendOpenSSLPlugin)
    else()
        qt5_import_plugins(cohavora_app
            INCLUDE_BY_TYPE platforms
                Qt5::QXcbIntegrationPlugin Qt5::QOffscreenIntegrationPlugin
            INCLUDE_BY_TYPE imageformats
                Qt5::QGifPlugin Qt5::QICOPlugin
                Qt5::QWebpPlugin Qt5::QSvgPlugin
            INCLUDE_BY_TYPE iconengines Qt5::QSvgIconPlugin)
    endif()
    cohavora_optimize_target_for_size(cohavora_app)
    return()
endif()

include(${PROJECT_SOURCE_DIR}/cmake/CohavoraUpdates.cmake)

add_library(cohavora_app_shell OBJECT
    ${PROJECT_SOURCE_DIR}/src/app/automation_ws_options.cpp
    ${PROJECT_SOURCE_DIR}/src/app/automation_ws_options.h
    ${PROJECT_SOURCE_DIR}/src/ui/login_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/login_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/active_sessions_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/active_sessions_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/sidebar_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/sidebar_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/action_card_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/action_card_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_model.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_model.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_delegate.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_delegate.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_list_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_booking_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_booking_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_detail_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_detail_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/schedule_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/schedule_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/main_shell_window.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_context_menus.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_context_menus.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_game_overlay_window.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_game_overlay_window.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_main_window.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_main_window.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_message_view.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_message_view.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_modals.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_modals.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_ui_palette.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_ui_palette.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_voice_console_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/channel_voice_console_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/create_guild_wizard_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/create_guild_wizard_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/friends_sidebar_panel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/friends_sidebar_panel.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/friends_workspace_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/friends_workspace_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_channel_sidebar_panel.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_channel_sidebar_panel.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_channel_tree_model.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_channel_tree_model.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_member_roster_view.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_member_roster_view.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_rail_view.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/guild_rail_view.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/quick_switcher_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/quick_switcher_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/text_channel_workspace_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/text_channel_workspace_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/channel/voice_stage_workspace_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/channel/voice_stage_workspace_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_main_window.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_main_window.h
    ${PROJECT_SOURCE_DIR}/src/ui/detail/settings_ui_helpers.h
    ${PROJECT_SOURCE_DIR}/src/ui/theme_gallery_model.h
    ${PROJECT_SOURCE_DIR}/src/ui/theme_gallery_model.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/theme_gallery_delegate.h
    ${PROJECT_SOURCE_DIR}/src/ui/theme_gallery_delegate.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/copilot_settings_page.h
    ${PROJECT_SOURCE_DIR}/src/ui/copilot_settings_page.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/settings_dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/settings_dialog.h
    ${PROJECT_SOURCE_DIR}/src/ui/audio_device_test_controller.h
    ${PROJECT_SOURCE_DIR}/src/ui/camera_preview_widget.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/camera_preview_widget.h
    ${PROJECT_SOURCE_DIR}/src/ui/meeting_ui_integration.h
    ${PROJECT_SOURCE_DIR}/src/ui/translation_pack_downloader.h
    ${PROJECT_SOURCE_DIR}/src/ui/translation_pack_downloader.cpp
    ${PROJECT_SOURCE_DIR}/src/core/whiteboard/whiteboard_transport.h
)

if(WIN32)
    target_sources(cohavora_app_shell PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/audio_device_test_controller.cpp)
else()
    target_sources(cohavora_app_shell PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/audio_device_test_controller_linux.cpp)
endif()

target_include_directories(cohavora_app_shell BEFORE PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${WEBRTC_ROOT}/include/third_party/libyuv/include)

target_link_libraries(cohavora_app_shell PRIVATE
    cohavora::desktop_ui_runtime
    cohavora_meeting_widgets
    cohavora_video_canvas_ui
    cohavora_meeting_window_ui
    cohavora_device_discovery
    cohavora_meeting_network
    cohavora_meeting_runtime
    cohavora_agent
    cohavora_qt_video_render
    cohavora_whiteboard_ui
    cohavora_ui_theme
    cohavora_ui_translations
    cohavora_updates
    cohavora_core)
if(COHAVORA_ENABLE_AUTOMATION_WS)
    target_compile_definitions(cohavora_app_shell PRIVATE COHAVORA_ENABLE_AUTOMATION_WS=1)
endif()
if(COHAVORA_ENABLE_DEBUG_OPTIONS)
    target_compile_definitions(cohavora_app_shell PRIVATE
        "$<$<CONFIG:Release,MinSizeRel>:COHAVORA_ENABLE_DEBUG_OPTIONS=0>"
        "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:COHAVORA_ENABLE_DEBUG_OPTIONS=1>")
else()
    target_compile_definitions(cohavora_app_shell PRIVATE COHAVORA_ENABLE_DEBUG_OPTIONS=0)
endif()
if(WIN32)
    target_link_libraries(cohavora_app_shell PRIVATE version)
    target_compile_definitions(cohavora_app_shell PRIVATE
        WIN32
        _WINDOWS
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WINSOCK_DEPRECATED_NO_WARNINGS
        CRL_USE_WINAPI
        ASIO_STANDALONE
        WEBRTC_WIN)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(TARGET ${COHAVORA_QT_NS}::WaylandClient)
        target_link_libraries(cohavora_app_shell PRIVATE ${COHAVORA_QT_NS}::WaylandClient)
    endif()
    if(CMAKE_DL_LIBS)
        target_link_libraries(cohavora_app_shell PRIVATE ${CMAKE_DL_LIBS})
    endif()
    if(COHAVORA_QT_NS STREQUAL "Qt5" AND TARGET Qt5::GuiPrivate)
        target_link_libraries(cohavora_app_shell PRIVATE Qt5::GuiPrivate)
    endif()
endif()
target_compile_definitions(cohavora_app_shell PRIVATE
    COHAVORA_VERSION="${PROJECT_VERSION}")
set_target_properties(cohavora_app_shell PROPERTIES
    AUTOMOC ON
    FOLDER "meeting/ui")
if(MSVC)
    target_compile_options(cohavora_app_shell PRIVATE /utf-8)
endif()

add_executable(cohavora_app
    main_meeting_app.cpp
    debug_login_options.cpp
    debug_login_options.h
)

target_include_directories(cohavora_app BEFORE PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${WEBRTC_ROOT}/include/third_party/libyuv/include)

target_link_libraries(cohavora_app PRIVATE
    cohavora_app_shell
    cohavora::desktop_ui_runtime
    cohavora_meeting_widgets
    cohavora_video_canvas_ui
    cohavora_meeting_window_ui
    cohavora_device_discovery
    cohavora_meeting_network
    cohavora_meeting_runtime
    cohavora_agent
    cohavora_qt_video_render
    cohavora_whiteboard_ui
    cohavora_ui_theme
    cohavora_ui_translations
    cohavora_updates
    cohavora_core)
if(COHAVORA_ENABLE_AUTOMATION_WS)
    target_sources(cohavora_app PRIVATE
        ${PROJECT_SOURCE_DIR}/src/app/automation_host_bridge.cpp
        ${PROJECT_SOURCE_DIR}/src/app/automation_host_bridge.h)
    target_link_libraries(cohavora_app PRIVATE cohavora_automation_ws)
    target_compile_definitions(cohavora_app PRIVATE COHAVORA_ENABLE_AUTOMATION_WS=1)
endif()
if(WIN32)
    target_link_libraries(cohavora_app PRIVATE version)
endif()

set_target_properties(cohavora_app PROPERTIES
    AUTOMOC ON
    OUTPUT_NAME "Cohavora")
target_compile_definitions(cohavora_app PRIVATE
    COHAVORA_VERSION="${PROJECT_VERSION}")
if(COHAVORA_ENABLE_DEBUG_OPTIONS)
    target_compile_definitions(cohavora_app PRIVATE
        "$<$<CONFIG:Release,MinSizeRel>:COHAVORA_ENABLE_DEBUG_OPTIONS=0>"
        "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:COHAVORA_ENABLE_DEBUG_OPTIONS=1>")
else()
    target_compile_definitions(cohavora_app PRIVATE COHAVORA_ENABLE_DEBUG_OPTIONS=0)
endif()
if(WIN32)
    set_target_properties(cohavora_app PROPERTIES WIN32_EXECUTABLE TRUE)
    enable_language(RC)
    configure_file(cohavora.rc.in "${CMAKE_CURRENT_BINARY_DIR}/cohavora.rc" @ONLY)
    target_sources(cohavora_app PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/cohavora.rc"
        "${CMAKE_CURRENT_SOURCE_DIR}/cohavora.manifest")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/cohavora.rc" PROPERTIES
        OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/src/ui/icons/cohavora.ico")

    set(cohavora_resource_files
        "${CMAKE_CURRENT_BINARY_DIR}/cohavora.rc"
        "${CMAKE_CURRENT_SOURCE_DIR}/cohavora.manifest")
    get_target_property(nlohmann_json_interface_sources
        nlohmann_json::nlohmann_json INTERFACE_SOURCES)
    foreach(interface_source IN LISTS nlohmann_json_interface_sources)
        if(interface_source MATCHES "\\.natvis$")
            list(APPEND cohavora_resource_files "${interface_source}")
        endif()
    endforeach()
    source_group("Resources" FILES ${cohavora_resource_files})
endif()
option(COHAVORA_PRUNE_QT_PLUGINS
    "Exclude unused static Qt6 imageformats/TLS plugins on Windows"
    ON)
if(WIN32 AND COHAVORA_QT_NS STREQUAL "Qt6" AND COHAVORA_PRUNE_QT_PLUGINS)
    qt_import_plugins(cohavora_app
        EXCLUDE_BY_TYPE imageformats
        INCLUDE Qt6::QJpegPlugin Qt6::QGifPlugin Qt6::QICOPlugin Qt6::QSvgPlugin Qt6::QWebpPlugin
        EXCLUDE_BY_TYPE tls
        INCLUDE Qt6::QSchannelBackendPlugin)
endif()

if(WIN32)
target_compile_definitions(cohavora_app PRIVATE
    WIN32
    _WINDOWS
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WINSOCK_DEPRECATED_NO_WARNINGS
    CRL_USE_WINAPI
    ASIO_STANDALONE
    WEBRTC_WIN)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(COHAVORA_QT_NS STREQUAL "Qt6")
        if(TARGET Qt6::WaylandClient)
            target_link_libraries(cohavora_app PRIVATE Qt6::WaylandClient)
        endif()
        qt_import_plugins(cohavora_app
            INCLUDE_BY_TYPE platforms Qt6::QWaylandIntegrationPlugin Qt6::QXcbIntegrationPlugin Qt6::QOffscreenIntegrationPlugin
            INCLUDE_BY_TYPE wayland-shell-integration Qt6::QWaylandXdgShellIntegrationPlugin
            INCLUDE_BY_TYPE wayland-decoration-client Qt6::QWaylandBradientDecorationPlugin
            INCLUDE_BY_TYPE wayland-graphics-integration-client Qt6::QWaylandEglClientBufferPlugin
            INCLUDE_BY_TYPE imageformats Qt6::QJpegPlugin Qt6::QGifPlugin Qt6::QICOPlugin Qt6::QWebpPlugin Qt6::QSvgPlugin
            INCLUDE_BY_TYPE iconengines Qt6::QSvgIconPlugin
            INCLUDE_BY_TYPE tls Qt6::QTlsBackendOpenSSLPlugin)
    elseif(COHAVORA_QT_NS STREQUAL "Qt5")
        target_link_libraries(cohavora_app PRIVATE Qt5::WaylandClient)
        qt5_import_plugins(cohavora_app
            INCLUDE_BY_TYPE platforms Qt5::QWaylandIntegrationPlugin Qt5::QXcbIntegrationPlugin Qt5::QOffscreenIntegrationPlugin
            INCLUDE_BY_TYPE wayland-shell-integration Qt5::QWaylandXdgShellIntegrationPlugin
            INCLUDE_BY_TYPE wayland-decoration-client Qt5::QWaylandBradientDecorationPlugin
            INCLUDE_BY_TYPE wayland-graphics-integration-client Qt5::QWaylandEglClientBufferPlugin
            INCLUDE_BY_TYPE imageformats Qt5::QJpegPlugin Qt5::QGifPlugin Qt5::QICOPlugin Qt5::QWebpPlugin Qt5::QSvgPlugin
            INCLUDE_BY_TYPE iconengines Qt5::QSvgIconPlugin)
    else()
        target_link_options(cohavora_app PRIVATE -Wl,--allow-shlib-undefined)
    endif()
endif()

if(CMAKE_CONFIGURATION_TYPES)
    set(_cohavora_app_renderer_dest "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
else()
    set(_cohavora_app_renderer_dest "${CMAKE_CURRENT_BINARY_DIR}")
endif()
livekit_deploy_renderer(cohavora_app
    GROUP app
    DESTINATION "${_cohavora_app_renderer_dest}")
if(COHAVORA_STAGE_EXTERNAL_TRANSLATIONS AND TARGET cohavora_ui_translations)
    get_target_property(_cohavora_ext_qm_files cohavora_ui_translations COHAVORA_EXTERNAL_QM_FILES)
    if(_cohavora_ext_qm_files)
        add_custom_command(TARGET cohavora_app POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:cohavora_app>/translations"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                ${_cohavora_ext_qm_files}
                "$<TARGET_FILE_DIR:cohavora_app>/translations"
            VERBATIM)
    endif()
    unset(_cohavora_ext_qm_files)
endif()
cohavora_optimize_target_for_size(
    cohavora_app_shell
    cohavora_app)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND COHAVORA_WEBRTC_HAS_LINUX_VAAPI)
    # Only the reviewed private runtime is deployed. Its FFmpeg symbols remain
    # inside the DSO; the application never links another public libavcodec.
    set_property(TARGET cohavora_app APPEND PROPERTY BUILD_RPATH "$ORIGIN")
    set_property(TARGET cohavora_app APPEND PROPERTY LINK_DEPENDS
        "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}")
    add_custom_command(TARGET cohavora_app POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${COHAVORA_WEBRTC_LINUX_VAAPI_RUNTIME}"
            "$<TARGET_FILE_DIR:cohavora_app>/libcohavora_vaapi_runtime.so.1"
        VERBATIM)
endif()
