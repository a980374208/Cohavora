include_guard(GLOBAL)

if(ANDROID)
    set(cohavora_jni_default ON)
else()
    set(cohavora_jni_default OFF)
endif()

option(COHAVORA_BUILD_JNI
    "Build libcohavora_kernel_jni shared library"
    ${cohavora_jni_default})

if(NOT COHAVORA_BUILD_JNI)
    return()
endif()

add_library(cohavora_kernel_jni SHARED
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/cohavora_kernel_jni.cpp
    ${PROJECT_SOURCE_DIR}/src/kernel_jni/kernel_v1_jni.cpp
)

target_link_libraries(cohavora_kernel_jni PRIVATE
    cohavora_kernel_c
)

set_target_properties(cohavora_kernel_jni PROPERTIES
    AUTOMOC OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    FOLDER "kernel"
)

if(ANDROID)
    find_library(COHAVORA_ANDROID_LOG_LIB log REQUIRED)
    target_link_libraries(cohavora_kernel_jni PRIVATE "${COHAVORA_ANDROID_LOG_LIB}")
    target_link_options(cohavora_kernel_jni PRIVATE "-Wl,-z,max-page-size=16384")
elseif(WIN32)
    target_compile_options(cohavora_kernel_jni PRIVATE /utf-8)
endif()

if(NOT ANDROID)
    find_package(JNI REQUIRED)
    target_link_libraries(cohavora_kernel_jni PRIVATE JNI::JNI)
endif()
