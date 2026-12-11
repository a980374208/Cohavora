# Copyright 2026 Cohavora Authors.
# SPDX-License-Identifier: Apache-2.0

add_library(cohavora_ios_host STATIC CohavoraRoomHost.mm CohavoraPollVotersViewController.mm)
set_target_properties(cohavora_ios_host PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
target_include_directories(cohavora_ios_host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(cohavora_ios_host PRIVATE -fobjc-arc)
target_link_libraries(cohavora_ios_host PUBLIC
    cohavora_kernel_c
    cohavora_business_c
    "-framework Foundation"
    "-framework UIKit"
    "-framework Security"
    "-framework AVFoundation"
)
