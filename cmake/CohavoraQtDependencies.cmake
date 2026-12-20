# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

if(WIN32)
    set(COHAVORA_QT_VERSION "6.11.0")
    set(COHAVORA_QT_NS "Qt6" CACHE INTERNAL "Active Qt CMake namespace")
else()
    set(COHAVORA_QT_VERSION "5.15.18")
    set(COHAVORA_QT_NS "Qt5" CACHE INTERNAL "Active Qt CMake namespace")
endif()

macro(cohavora_qt_add_resources out_var)
    if(COHAVORA_QT_NS STREQUAL "Qt6")
        qt6_add_resources(${out_var} ${ARGN})
    else()
        qt5_add_resources(${out_var} ${ARGN})
    endif()
endmacro()

function(cohavora_define_desktop_ui_runtime)
    if(TARGET cohavora_desktop_ui_runtime)
        return()
    endif()
    foreach(required_target IN ITEMS
            cohavora_qt_application_runtime
            desktop_lib_ui desktop_lib_base desktop_lib_crl desktop_lz4)
        if(NOT TARGET ${required_target})
            message(FATAL_ERROR
                "cohavora_define_desktop_ui_runtime requires ${required_target}")
        endif()
    endforeach()

    add_library(cohavora_desktop_ui_runtime INTERFACE)
    add_library(cohavora::desktop_ui_runtime ALIAS cohavora_desktop_ui_runtime)
    target_include_directories(cohavora_desktop_ui_runtime BEFORE INTERFACE
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/lib_ui
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/gen
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/gen/styles
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/lib_base
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/lib_rpl
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/lib_crl
        ${QT_PATH}/include/QtCore/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtCore/${COHAVORA_QT_VERSION}/QtCore
        ${QT_PATH}/include/QtGui/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtGui/${COHAVORA_QT_VERSION}/QtGui
        ${QT_PATH}/include/QtWidgets/${COHAVORA_QT_VERSION}
        ${QT_PATH}/include/QtWidgets/${COHAVORA_QT_VERSION}/QtWidgets
        $<$<BOOL:${WIN32}>:${TDESKTOP_LIBS_DIR}/zlib/include>)
    target_include_directories(cohavora_desktop_ui_runtime SYSTEM BEFORE INTERFACE
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/ThirdParty/GSL/include
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/ThirdParty/range-v3/include
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/ThirdParty/expected/include
        ${PROJECT_SOURCE_DIR}/src/ui/tdesktop/ThirdParty/xxHash)
    target_link_libraries(cohavora_desktop_ui_runtime INTERFACE
        cohavora_qt_application_runtime
        desktop_lib_ui
        desktop_lib_base
        desktop_lib_crl
        desktop_lz4
        ${CMAKE_DL_LIBS})
endfunction()

if(UNIX)
    if(APPLE)
        message(FATAL_ERROR "Qt desktop dependencies are not used on Apple platforms.")
    endif()
    macro(cohavora_configure_qt_dependencies)
        cmake_parse_arguments(qt "" "QT_ROOT;LIBRARIES_ROOT" "" ${ARGN})
        if(NOT qt_QT_ROOT)
            message(FATAL_ERROR "cohavora_configure_qt_dependencies requires QT_ROOT")
        endif()
        set(qt_package_dir "${qt_QT_ROOT}/lib/cmake/Qt5")
        set(qt_components Core Gui Widgets Svg Network DBus)
        find_package(Qt5 ${COHAVORA_QT_VERSION} EXACT CONFIG REQUIRED
            COMPONENTS ${qt_components}
            PATHS "${qt_package_dir}"
            NO_DEFAULT_PATH)

        if(COHAVORA_LINUX_PRODUCT_UI)
            if(NOT EXISTS "${qt_QT_ROOT}/lib/cmake/Qt5WaylandClient/Qt5WaylandClientConfig.cmake")
                message(FATAL_ERROR "ubuntu-product requires the matching static Qt 5.15.18 QtWayland SDK; set QT_ROOT to that installation. The basic ubuntu preset remains available with the original SDK.")
            endif()
            find_package(Qt5 ${COHAVORA_QT_VERSION} EXACT CONFIG REQUIRED
                COMPONENTS WaylandClient PATHS "${qt_package_dir}" NO_DEFAULT_PATH)
        endif()

        add_library(cohavora_qt_core_runtime INTERFACE)
        add_library(cohavora::qt_core_runtime ALIAS cohavora_qt_core_runtime)
        target_link_libraries(cohavora_qt_core_runtime INTERFACE Qt5::Core)

        add_library(cohavora_qt_network_runtime INTERFACE)
        add_library(cohavora::qt_network_runtime ALIAS cohavora_qt_network_runtime)
        target_link_libraries(cohavora_qt_network_runtime INTERFACE Qt5::Network)

        add_library(cohavora_qt_gui_runtime INTERFACE)
        add_library(cohavora::qt_gui_runtime ALIAS cohavora_qt_gui_runtime)
        target_link_libraries(cohavora_qt_gui_runtime INTERFACE Qt5::Gui)

        add_library(cohavora_qt_widgets_runtime INTERFACE)
        add_library(cohavora::qt_widgets_runtime ALIAS cohavora_qt_widgets_runtime)
        target_link_libraries(cohavora_qt_widgets_runtime INTERFACE Qt5::Widgets)

        add_library(cohavora_qt_svg_runtime INTERFACE)
        add_library(cohavora::qt_svg_runtime ALIAS cohavora_qt_svg_runtime)
        target_link_libraries(cohavora_qt_svg_runtime INTERFACE Qt5::Svg)

        add_library(cohavora_qt_application_runtime INTERFACE)
        add_library(cohavora::qt_application_runtime ALIAS cohavora_qt_application_runtime)
        target_link_libraries(cohavora_qt_application_runtime INTERFACE
            cohavora_qt_widgets_runtime cohavora_qt_network_runtime
            cohavora_qt_svg_runtime)

        message(STATUS "[Qt] Using ${CMAKE_SYSTEM_NAME} Qt ${COHAVORA_QT_VERSION}: ${qt_QT_ROOT}")
    endmacro()
    return()
endif()

function(cohavora_import_configured_archive target release_location debug_location)
    if(TARGET ${target})
        return()
    endif()
    foreach(location IN ITEMS "${release_location}" "${debug_location}")
        if(NOT EXISTS "${location}")
            message(FATAL_ERROR
                "The prebuilt dependency for ${target} is missing: ${location}")
        endif()
    endforeach()

    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Debug")
        set(selected_debug_location "${debug_location}")
    else()
        set(selected_debug_location "${release_location}")
    endif()

    add_library(${target} STATIC IMPORTED GLOBAL)
    set_target_properties(${target} PROPERTIES
        IMPORTED_CONFIGURATIONS "Debug;Release"
        IMPORTED_LOCATION "${release_location}"
        IMPORTED_LOCATION_DEBUG "${selected_debug_location}"
        IMPORTED_LOCATION_RELEASE "${release_location}"
        MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release
        MAP_IMPORTED_CONFIG_MINSIZEREL Release)
endfunction()

function(cohavora_copy_qt_compile_usage target qt_target)
    foreach(property IN ITEMS
            INTERFACE_COMPILE_DEFINITIONS
            INTERFACE_COMPILE_FEATURES
            INTERFACE_COMPILE_OPTIONS
            INTERFACE_INCLUDE_DIRECTORIES)
        get_target_property(value ${qt_target} ${property})
        if(value AND NOT value MATCHES "-NOTFOUND$")
            set_property(TARGET ${target} APPEND PROPERTY ${property} "${value}")
        endif()
    endforeach()
endfunction()

function(cohavora_sanitize_qt_link_archives target qt_root)
    foreach(property IN ITEMS
            INTERFACE_LINK_LIBRARIES
            IMPORTED_LINK_INTERFACE_LIBRARIES_DEBUG
            IMPORTED_LINK_INTERFACE_LIBRARIES_RELEASE)
        get_target_property(value ${target} ${property})
        if(NOT value OR value MATCHES "-NOTFOUND$")
            continue()
        endif()
        string(REPLACE "\\" "/" value "${value}")
        string(REGEX REPLACE "/+" "/" value "${value}")
        foreach(separator IN ITEMS "/lib/" "/lib//")
            string(REPLACE "${qt_root}${separator}libEGL.lib"
                "cohavora_dep_angle" value "${value}")
            string(REPLACE "${qt_root}${separator}libGLESv2.lib"
                "cohavora_dep_angle" value "${value}")
        endforeach()
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/libwebp/out/[^/;>]+/x64/lib/(lib)?webp\\.lib"
            "WebP::webp" value "${value}")
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/libwebp/out/[^/;>]+/x64/lib/(lib)?webpdemux\\.lib"
            "WebP::webpdemux" value "${value}")
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/libwebp/out/[^/;>]+/x64/lib/(lib)?webpmux\\.lib"
            "WebP::libwebpmux" value "${value}")
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/mozjpeg/(Debug|Release)/jpeg-static\\.lib"
            "cohavora_dep_mozjpeg" value "${value}")
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/openssl3/(out|out\\.dbg)/libssl\\.lib"
            "OpenSSL::SSL" value "${value}")
        string(REGEX REPLACE
            "[A-Za-z]:/+[^;>]*/openssl3/(out|out\\.dbg)/libcrypto\\.lib"
            "OpenSSL::Crypto" value "${value}")
        set_property(TARGET ${target} PROPERTY ${property} "${value}")
    endforeach()

    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Release")
        set_property(TARGET ${target} PROPERTY MAP_IMPORTED_CONFIG_DEBUG Release)
        foreach(property IN ITEMS LOCATION IMPLIB SONAME)
            get_target_property(release_value ${target} IMPORTED_${property}_RELEASE)
            if(release_value AND NOT release_value MATCHES "-NOTFOUND$")
                set_property(TARGET ${target} PROPERTY
                    IMPORTED_${property}_DEBUG "${release_value}")
            endif()
        endforeach()

        # Qt 5's static package embeds explicit CONFIG:Debug expressions in
        # INTERFACE_LINK_LIBRARIES. Use its sanitized Release closure when the
        # project Debug configuration intentionally selects Release dependencies.
        get_target_property(release_dependencies ${target}
            IMPORTED_LINK_INTERFACE_LIBRARIES_RELEASE)
        if(release_dependencies AND NOT release_dependencies MATCHES "-NOTFOUND$")
            set_property(TARGET ${target} PROPERTY
                INTERFACE_LINK_LIBRARIES "${release_dependencies}")
        endif()
    endif()
endfunction()

macro(cohavora_configure_qt_dependencies)
    cmake_parse_arguments(qt "" "QT_ROOT;LIBRARIES_ROOT" "" ${ARGN})
    if(NOT qt_QT_ROOT OR NOT qt_LIBRARIES_ROOT)
        message(FATAL_ERROR
            "cohavora_configure_qt_dependencies requires QT_ROOT and LIBRARIES_ROOT")
    endif()
    if(TARGET cohavora_qt_application_runtime)
        message(FATAL_ERROR "Cohavora Qt dependencies were configured more than once")
    endif()

    set(qt_package_dir "${qt_QT_ROOT}/lib/cmake/Qt6")
    if(NOT EXISTS "${qt_package_dir}/Qt6Config.cmake")
        message(FATAL_ERROR
            "Qt ${COHAVORA_QT_VERSION} package metadata is missing: ${qt_package_dir}")
    endif()

    cohavora_import_configured_archive(cohavora_dep_zlib
        "${qt_LIBRARIES_ROOT}/zlib/Release/zlibstatic.lib"
        "${qt_LIBRARIES_ROOT}/zlib/Debug/zlibstaticd.lib")
    cohavora_import_configured_archive(cohavora_dep_mozjpeg
        "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib"
        "${qt_LIBRARIES_ROOT}/mozjpeg/Debug/jpeg-static.lib")

    set(JPEG_INCLUDE_DIR "${qt_LIBRARIES_ROOT}/mozjpeg" CACHE PATH "mozjpeg include dir" FORCE)
    set(JPEG_LIBRARY "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib" CACHE FILEPATH "mozjpeg library" FORCE)
    set(JPEG_LIBRARY_RELEASE "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib" CACHE FILEPATH "mozjpeg release library" FORCE)
    set(JPEG_LIBRARY_DEBUG "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib" CACHE FILEPATH "mozjpeg debug library" FORCE)

    find_package(Qt6 ${COHAVORA_QT_VERSION} EXACT CONFIG REQUIRED
        COMPONENTS Core CorePrivate Gui GuiPrivate Widgets WidgetsPrivate Svg Network OpenGL OpenGLWidgets
        PATHS "${qt_QT_ROOT}/lib/cmake"
        NO_DEFAULT_PATH)
    if(TARGET JPEG::JPEG)
        set_target_properties(JPEG::JPEG PROPERTIES
            IMPORTED_LOCATION "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib"
            IMPORTED_LOCATION_DEBUG "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib"
            IMPORTED_LOCATION_RELEASE "${qt_LIBRARIES_ROOT}/mozjpeg/release/jpeg-static.lib"
            MAP_IMPORTED_CONFIG_DEBUG Release
            MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release
            MAP_IMPORTED_CONFIG_MINSIZEREL Release)
    endif()
    if(NOT Qt6Core_VERSION VERSION_EQUAL COHAVORA_QT_VERSION)
        message(FATAL_ERROR
            "Expected Qt ${COHAVORA_QT_VERSION}, found ${Qt6Core_VERSION} at ${Qt6_DIR}")
    endif()

    if(COHAVORA_DEBUG_DEPENDENCY_ABI STREQUAL "Release")
        get_property(imported_targets DIRECTORY PROPERTY IMPORTED_TARGETS)
        foreach(imported_target IN LISTS imported_targets)
            if(imported_target MATCHES "^Qt6::")
                set_property(TARGET ${imported_target} PROPERTY MAP_IMPORTED_CONFIG_DEBUG Release)
                set_property(TARGET ${imported_target} PROPERTY MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
                set_property(TARGET ${imported_target} PROPERTY MAP_IMPORTED_CONFIG_MINSIZEREL Release)
            endif()
        endforeach()
    endif()

    add_library(cohavora_qt_core_runtime INTERFACE)
    add_library(cohavora::qt_core_runtime ALIAS cohavora_qt_core_runtime)
    target_link_libraries(cohavora_qt_core_runtime INTERFACE Qt6::Core)

    add_library(cohavora_qt_network_runtime INTERFACE)
    add_library(cohavora::qt_network_runtime ALIAS cohavora_qt_network_runtime)
    target_link_libraries(cohavora_qt_network_runtime INTERFACE
        cohavora_qt_core_runtime
        Qt6::Network)

    add_library(cohavora_qt_gui_runtime INTERFACE)
    add_library(cohavora::qt_gui_runtime ALIAS cohavora_qt_gui_runtime)
    target_link_libraries(cohavora_qt_gui_runtime INTERFACE
        cohavora_qt_core_runtime
        Qt6::Gui
        Qt6::OpenGL)

    add_library(cohavora_qt_widgets_runtime INTERFACE)
    add_library(cohavora::qt_widgets_runtime ALIAS cohavora_qt_widgets_runtime)
    target_link_libraries(cohavora_qt_widgets_runtime INTERFACE
        cohavora_qt_gui_runtime
        cohavora_qt_network_runtime
        Qt6::Widgets
        Qt6::OpenGLWidgets
        cohavora_dep_zlib)

    add_library(cohavora_qt_svg_runtime INTERFACE)
    add_library(cohavora::qt_svg_runtime ALIAS cohavora_qt_svg_runtime)
    target_link_libraries(cohavora_qt_svg_runtime INTERFACE
        cohavora_qt_widgets_runtime
        Qt6::Svg)

    add_library(cohavora_qt_application_runtime INTERFACE)
    add_library(cohavora::qt_application_runtime ALIAS
        cohavora_qt_application_runtime)
    target_link_libraries(cohavora_qt_application_runtime INTERFACE
        cohavora_qt_svg_runtime
        Qt6::QWindowsIntegrationPlugin
        Qt6::QModernWindowsStylePlugin
        Qt6::QSvgPlugin
        Qt6::QSvgIconPlugin
        Qt6::QJpegPlugin
        Qt6::QGifPlugin
        Qt6::QICOPlugin
        WebP::webpdemux
        WebP::libwebpmux
        WebP::webp
        cohavora_dep_mozjpeg
        Dwmapi UxTheme dxgi d3d11 d3d12 d3dcompiler dxguid opengl32)
    if(TARGET Qt6::QWebpPlugin)
        target_link_libraries(cohavora_qt_application_runtime INTERFACE Qt6::QWebpPlugin)
    endif()

    message(STATUS
        "[Qt] Using pinned ${COHAVORA_QT_VERSION} package "
        "(Debug ABI: ${COHAVORA_DEBUG_DEPENDENCY_ABI}): ${qt_QT_ROOT}")
endmacro()
