# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# Telegram Desktop UI Core Framework (Native CMake Subproject)
# Self-contained pure C++ implementation for LiveKit Client UI
#
# The upstream submodule sources stay untouched. Each library below compiles an
# explicit whitelist: the symbol-reachable closure of what Cohavora's product
# targets and Qt UI tests actually link. When product code starts using a new
# toolkit symbol, add the providing translation unit here.

if(APPLE)
    message(FATAL_ERROR
        "tdesktop Qt UI is not supported on Apple platforms; use COHAVORA_BUILD_KERNEL_ONLY=ON.")
endif()

cohavora_group_qt_generated_sources()

set(TDESKTOP_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR})

# Select platform sources in this product wrapper; the pinned toolkit submodules
# stay unmodified. Qt's own private targets carry the matching SDK include paths.
if(UNIX AND NOT APPLE)
    find_package(${COHAVORA_QT_NS} ${COHAVORA_QT_VERSION} EXACT CONFIG REQUIRED
        COMPONENTS DBus
        PATHS "${QT_PATH}/lib/cmake/${COHAVORA_QT_NS}"
        NO_DEFAULT_PATH)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(TDESKTOP_GIO REQUIRED IMPORTED_TARGET gio-2.0)
    set(TDESKTOP_PLATFORM_DEFINITIONS CRL_USE_QT)
    set(TDESKTOP_PLATFORM_LIBRARIES ${CMAKE_DL_LIBS})
else()
    set(TDESKTOP_PLATFORM_DEFINITIONS
        WIN32 _WINDOWS UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX CRL_USE_WINAPI)
    set(TDESKTOP_PLATFORM_LIBRARIES Dwmapi UxTheme Version)
endif()

# --- 1. desktop_lz4 (lz4 & xxHash) ---
add_library(desktop_lz4 STATIC
    ThirdParty/lz4/lib/lz4.c
    ThirdParty/xxHash/xxhash.c
)
target_include_directories(desktop_lz4 PUBLIC
    ThirdParty/lz4/lib
    ThirdParty/xxHash
)

# --- 2. desktop_lib_crl (Concurrency Runtime Library) ---
set(CRL_SOURCES
    lib_crl/crl/common/crl_common_on_main.cpp
    lib_crl/crl/common/crl_common_queue.cpp
    lib_crl/crl/crl_time.cpp)
if(WIN32)
    list(APPEND CRL_SOURCES
        lib_crl/crl/winapi/crl_winapi_async.cpp
        lib_crl/crl/winapi/crl_winapi_list.cpp
        lib_crl/crl/winapi/crl_winapi_time.cpp)
else()
    # CRL_USE_QT builds use the generic lock-free list and the POSIX clock.
    list(APPEND CRL_SOURCES
        lib_crl/crl/common/crl_common_list.cpp
        lib_crl/crl/linux/crl_linux_time.cpp)
endif()

add_library(desktop_lib_crl STATIC ${CRL_SOURCES})

target_include_directories(desktop_lib_crl PUBLIC
    ${TDESKTOP_SRC_DIR}/lib_crl
    ${TDESKTOP_SRC_DIR}/lib_rpl
    ${TDESKTOP_SRC_DIR}/lib_base
)
target_include_directories(desktop_lib_crl SYSTEM BEFORE PUBLIC
    ${TDESKTOP_SRC_DIR}/ThirdParty/GSL/include
)

target_compile_definitions(desktop_lib_crl PUBLIC ${TDESKTOP_PLATFORM_DEFINITIONS})
target_link_libraries(desktop_lib_crl PUBLIC ${COHAVORA_QT_NS}::Core)

# --- 3. desktop_lib_base (Base Utilities & Platform) ---
set(BASE_SOURCES
    lib_base/base/algorithm.cpp
    lib_base/base/assertion.cpp
    lib_base/base/bytes.cpp
    lib_base/base/call_delayed.cpp
    lib_base/base/concurrent_timer.cpp
    lib_base/base/crc32hash.cpp
    lib_base/base/debug_log.cpp
    lib_base/base/integration.cpp
    lib_base/base/options.cpp
    lib_base/base/parse_helper.cpp
    lib_base/base/qthelp_url.cpp
    lib_base/base/random.cpp
    lib_base/base/screen_reader_state.cpp
    lib_base/base/timer.cpp
    lib_base/base/unixtime.cpp)
if(WIN32)
    set(BASE_PLATFORM_SOURCES
        lib_base/base/platform/win/base_file_utilities_win.cpp
        lib_base/base/platform/win/base_screen_reader_state_win.cpp
        lib_base/base/platform/win/base_windows_safe_library.cpp
        lib_base/base/platform/win/base_windows_winrt.cpp)
else()
    # These toolkit Linux files only use Qt 5 or public system APIs. The other
    # Linux files require the upstream GI C++ generator / Qt 6 integration;
    # product adapters below implement the subset consumed by the shared UI.
    set(BASE_PLATFORM_SOURCES
        lib_base/base/platform/base_platform_info.cpp
        lib_base/base/platform/linux/base_info_linux.cpp
        lib_base/base/platform/linux/base_linux_library.cpp
        lib_base/base/platform/linux/base_linux_xcb_library.cpp
        lib_base/base/platform/linux/base_linux_xcb_utilities.cpp
        linux/qt5_platform.cpp
        linux/qt5_screen_reader.cpp)
endif()

add_library(desktop_lib_base STATIC
    ${BASE_SOURCES}
    ${BASE_PLATFORM_SOURCES}
)

target_precompile_headers(desktop_lib_base PRIVATE ${TDESKTOP_SRC_DIR}/lib_base/base/base_pch.h)

target_include_directories(desktop_lib_base PUBLIC
    ${TDESKTOP_SRC_DIR}/lib_base
    ${TDESKTOP_SRC_DIR}/lib_crl
    ${TDESKTOP_SRC_DIR}/lib_rpl
)
target_include_directories(desktop_lib_base SYSTEM BEFORE PUBLIC
    ${TDESKTOP_SRC_DIR}/ThirdParty/GSL/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/range-v3/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/expected/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/xxHash
)

target_link_libraries(desktop_lib_base PUBLIC
    desktop_lib_crl
    desktop_lz4
    OpenSSL::Crypto
    ${COHAVORA_QT_NS}::Core
    ${COHAVORA_QT_NS}::Gui
    ${COHAVORA_QT_NS}::Widgets
    ${TDESKTOP_PLATFORM_LIBRARIES}
)
if(UNIX AND NOT APPLE)
    target_compile_definitions(desktop_lib_base PRIVATE QT_NO_KEYWORDS)
    target_link_libraries(desktop_lib_base PRIVATE ${COHAVORA_QT_NS}::GuiPrivate ${COHAVORA_QT_NS}::DBus PkgConfig::TDESKTOP_GIO)
endif()

target_compile_definitions(desktop_lib_base PUBLIC ${TDESKTOP_PLATFORM_DEFINITIONS})

# --- 4. desktop_lib_ui (UI Widgets, Styles & Palette) ---
set(UI_SOURCES
    # Generated style / emoji data.
    gen/emoji.cpp
    gen/emoji_suggestions_data.cpp
    gen/styles/palette.cpp
    gen/styles/style_basic.cpp
    gen/styles/style_widgets.cpp
    # Emoji configuration and suggestions.
    lib_ui/emoji_suggestions/emoji_suggestions.cpp
    lib_ui/ui/emoji_config.cpp
    # Core widgets, accessibility, integration and utilities.
    lib_ui/ui/abstract_button.cpp
    lib_ui/ui/accessible/ui_accessible_item.cpp
    lib_ui/ui/accessible/ui_accessible_widget.cpp
    lib_ui/ui/basic_click_handlers.cpp
    lib_ui/ui/click_handler.cpp
    lib_ui/ui/delayed_activation.cpp
    lib_ui/ui/inactive_press.cpp
    lib_ui/ui/integration.cpp
    lib_ui/ui/round_rect.cpp
    lib_ui/ui/rp_widget.cpp
    lib_ui/ui/screen_reader_mode.cpp
    lib_ui/ui/ui_utility.cpp
    # Animations, images and GL detection.
    lib_ui/ui/effects/animation_value.cpp
    overrides/animations.cpp
    lib_ui/ui/effects/cross_animation.cpp
    lib_ui/ui/effects/numbers_animation.cpp
    lib_ui/ui/effects/panel_animation.cpp
    lib_ui/ui/effects/ripple_animation.cpp
    lib_ui/ui/effects/spoiler_mess.cpp
    lib_ui/ui/gl/gl_detection.cpp
    lib_ui/ui/gl/gl_shader.cpp
    lib_ui/ui/image/image_prepare.cpp
    # Style core.
    lib_ui/ui/style/style_core.cpp
    lib_ui/ui/style/style_core_color.cpp
    lib_ui/ui/style/style_core_direction.cpp
    lib_ui/ui/style/style_core_font.cpp
    lib_ui/ui/style/style_core_icon.cpp
    lib_ui/ui/style/style_core_palette.cpp
    lib_ui/ui/style/style_core_scale.cpp
    lib_ui/ui/style/style_palette_colorizer.cpp
    # Rich text layout engine.
    lib_ui/ui/text/custom_emoji_instance.cpp
    lib_ui/ui/text/text.cpp
    lib_ui/ui/text/text_block.cpp
    lib_ui/ui/text/text_block_parser.cpp
    lib_ui/ui/text/text_custom_emoji.cpp
    lib_ui/ui/text/text_entity.cpp
    lib_ui/ui/text/text_extended_data.cpp
    lib_ui/ui/text/text_html_tags.cpp
    lib_ui/ui/text/text_renderer.cpp
    lib_ui/ui/text/text_stack_engine.cpp
    lib_ui/ui/text/text_utilities.cpp
    lib_ui/ui/text/text_word_parser.cpp
    # Toasts and widgets pulled in transitively by text / integration.
    lib_ui/ui/toast/toast.cpp
    lib_ui/ui/toast/toast_manager.cpp
    lib_ui/ui/toast/toast_widget.cpp
    lib_ui/ui/widgets/box_content_divider.cpp
    lib_ui/ui/widgets/buttons.cpp
    lib_ui/ui/widgets/checkbox.cpp
    lib_ui/ui/widgets/fields/custom_field_object.cpp
    lib_ui/ui/widgets/fields/input_field.cpp
    lib_ui/ui/widgets/labels.cpp
    lib_ui/ui/widgets/menu/menu.cpp
    lib_ui/ui/widgets/menu/menu_action.cpp
    lib_ui/ui/widgets/menu/menu_common.cpp
    lib_ui/ui/widgets/menu/menu_item_base.cpp
    lib_ui/ui/widgets/menu/menu_separator.cpp
    lib_ui/ui/widgets/popup_menu.cpp
    lib_ui/ui/widgets/scroll_area.cpp
    lib_ui/ui/widgets/shadow.cpp
    lib_ui/ui/widgets/tooltip.cpp
    lib_ui/ui/wrap/padding_wrap.cpp)
if(UNIX AND NOT APPLE)
    list(APPEND UI_SOURCES
        lib_ui/ui/platform/linux/ui_utility_linux.cpp)
endif()

# Qt Resources (fonts and windows theme icons)
set(UI_RESOURCES lib_ui/fonts/fonts.qrc)
if(WIN32)
    list(APPEND UI_RESOURCES lib_ui/qt_conf/win.qrc)
endif()

cohavora_qt_add_resources(UI_QRC_SOURCES ${UI_RESOURCES})

add_library(desktop_lib_ui STATIC
    ${UI_SOURCES}
    ${UI_QRC_SOURCES}
)

target_precompile_headers(desktop_lib_ui PRIVATE ${TDESKTOP_SRC_DIR}/lib_ui/ui/ui_pch.h)
if(MSVC)
    target_compile_options(desktop_lib_ui PRIVATE /utf-8 /FI${TDESKTOP_SRC_DIR}/qt5_compat.h)
else()
    target_compile_options(desktop_lib_ui PRIVATE -include ${TDESKTOP_SRC_DIR}/qt5_compat.h)
    target_include_directories(desktop_lib_ui BEFORE PRIVATE ${TDESKTOP_SRC_DIR}/linux/include)
endif()

target_include_directories(desktop_lib_ui PUBLIC
    ${TDESKTOP_SRC_DIR}/lib_ui
    ${TDESKTOP_SRC_DIR}/gen
    ${TDESKTOP_SRC_DIR}/gen/styles
    ${TDESKTOP_SRC_DIR}/lib_ui/emoji_suggestions
    ${TDESKTOP_SRC_DIR}/lib_base
    ${TDESKTOP_SRC_DIR}/lib_crl
    ${TDESKTOP_SRC_DIR}/lib_rpl
)
target_include_directories(desktop_lib_ui SYSTEM BEFORE PUBLIC
    ${TDESKTOP_SRC_DIR}/ThirdParty/GSL/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/range-v3/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/expected/include
    ${TDESKTOP_SRC_DIR}/ThirdParty/xxHash
)

if(WIN32)
    target_include_directories(desktop_lib_ui PUBLIC
        ${TDESKTOP_LIBS_DIR}/mozjpeg
        ${QT_PATH}/include/QtGui/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtGui/${COHAVORA_QT_VERSION}/QtGui
        ${QT_PATH}/include/QtCore/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtCore/${COHAVORA_QT_VERSION}/QtCore
        ${QT_PATH}/include/QtWidgets/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtWidgets/${COHAVORA_QT_VERSION}/QtWidgets
    )
else()
    if(EXISTS "${QT_PATH}/lib/libqtlibjpeg.a")
        # Consume the JPEG headers and archives built with this exact static Qt.
        # A distro JPEG header may describe a different JPEG_LIB_VERSION ABI.
        target_include_directories(desktop_lib_ui PRIVATE ${QT_PATH}/include/qtlibjpeg)
        target_link_libraries(desktop_lib_ui PRIVATE
            ${QT_PATH}/lib/libqtlibjpeg.a
            ${QT_PATH}/lib/libqtlibjpeg12bits.a
            ${QT_PATH}/lib/libqtlibjpeg16bits.a
            ZLIB::ZLIB)
    else()
        find_package(JPEG QUIET)
        if(JPEG_FOUND)
            target_link_libraries(desktop_lib_ui PRIVATE JPEG::JPEG)
        elseif(EXISTS "/home/a/work/webrtc-cohavora-linux/src/third_party/libjpeg_turbo/src/jpeglib.h")
            target_include_directories(desktop_lib_ui PRIVATE "/home/a/work/webrtc-cohavora-linux/src/third_party/libjpeg_turbo/src")
            target_link_libraries(desktop_lib_ui PRIVATE "/home/a/work/webrtc-cohavora-linux/src/build/linux/debian_bullseye_amd64-sysroot/usr/lib/x86_64-linux-gnu/libjpeg.so")
        endif()
        target_link_libraries(desktop_lib_ui PRIVATE ZLIB::ZLIB)
    endif()
endif()

target_link_libraries(desktop_lib_ui PUBLIC
    desktop_lib_base
    desktop_lib_crl
    desktop_lz4
    ${COHAVORA_QT_NS}::Core
    ${COHAVORA_QT_NS}::Gui
    ${COHAVORA_QT_NS}::Widgets
    ${COHAVORA_QT_NS}::Svg
    ${TDESKTOP_PLATFORM_LIBRARIES}
)
if(WIN32)
    target_link_libraries(desktop_lib_ui PUBLIC
        Qt6::CorePrivate Qt6::GuiPrivate Qt6::WidgetsPrivate
        Qt6::OpenGL Qt6::OpenGLWidgets
        dxgi d3d11 dxguid)
else()
    target_link_libraries(desktop_lib_ui PUBLIC ${COHAVORA_QT_NS}::CorePrivate ${COHAVORA_QT_NS}::GuiPrivate ${COHAVORA_QT_NS}::WidgetsPrivate $<$<STREQUAL:${COHAVORA_QT_NS},Qt6>:Qt6::OpenGL;Qt6::OpenGLWidgets>)
    if(NOT APPLE)
        target_link_libraries(desktop_lib_ui PRIVATE ${COHAVORA_QT_NS}::DBus)
    endif()
endif()

target_compile_definitions(desktop_lib_ui PUBLIC ${TDESKTOP_PLATFORM_DEFINITIONS})
