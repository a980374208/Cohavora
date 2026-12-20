# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

# Desktop and Emscripten builds use the same host-side exporter. Keep Python
# discovery scoped so it does not change the application's toolchain settings.
option(COHAVORA_SYNC_WEB_THEME "Refresh offline theme designer assets on build" ON)
function(cohavora_sync_web_theme consumer)
    if(NOT COHAVORA_SYNC_WEB_THEME)
        return()
    endif()
    find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
    if(NOT Python3_Interpreter_FOUND)
        message(WARNING "Web theme sync requires host Python 3.10+. Offline assets were not refreshed.")
        return()
    endif()
    set(designer "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    get_filename_component(root "${designer}/../.." ABSOLUTE)
    set(manifest "${designer}/scripts/client_inputs.txt")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    file(STRINGS "${manifest}" inputs)
    list(TRANSFORM inputs PREPEND "${root}/")
    list(APPEND inputs "${manifest}" "${designer}/scripts/sync_shaders.py"
         "${designer}/scripts/client_tokens.py")
    set(stamp "${CMAKE_CURRENT_BINARY_DIR}/cohavora_web_theme.stamp")
    add_custom_command(OUTPUT "${stamp}"
        COMMAND "${Python3_EXECUTABLE}" -B "${designer}/scripts/sync_shaders.py"
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        DEPENDS ${inputs}
        COMMENT "Synchronizing client theme and effect parameters"
        VERBATIM)
    add_custom_target(cohavora_web_theme_sync DEPENDS "${stamp}")
    add_dependencies(${consumer} cohavora_web_theme_sync)
endfunction()
