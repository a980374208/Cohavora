include_guard(GLOBAL)

add_library(cohavora_kernel_c STATIC
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_kernel_c.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_c/cohavora_kernel_c.h
)

target_include_directories(cohavora_kernel_c PUBLIC
    "${PROJECT_SOURCE_DIR}/src/kernel_c"
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(cohavora_kernel_c PRIVATE
    cohavora_kernel
)

set_target_properties(cohavora_kernel_c PROPERTIES
    AUTOMOC OFF
    FOLDER "kernel"
)

if(MSVC)
    target_compile_options(cohavora_kernel_c PRIVATE /utf-8)
endif()
