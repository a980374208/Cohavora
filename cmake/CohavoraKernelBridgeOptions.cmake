# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

# Both the business core and WebP discovery consume these before target creation.
if(ANDROID)
    set(cohavora_jni_default ON)
else()
    set(cohavora_jni_default OFF)
endif()

option(COHAVORA_BUILD_JNI
    "Build libcohavora_kernel_jni shared library"
    ${cohavora_jni_default})

if(COHAVORA_IS_OHOS)
    set(cohavora_ohos_napi_default ON)
else()
    set(cohavora_ohos_napi_default OFF)
endif()

option(COHAVORA_BUILD_OHOS_NAPI
    "Build libcohavora_ohos_napi shared library for HarmonyOS NEXT"
    ${cohavora_ohos_napi_default})
