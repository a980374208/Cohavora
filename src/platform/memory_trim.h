// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(COHAVORA_HAS_MIMALLOC)
#include <mimalloc.h>
#endif
#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

namespace cohavora::platform {

inline void InitializeAllocatorRuntime() noexcept {
#if defined(COHAVORA_HAS_MIMALLOC)
    (void)mi_version();
#endif
}

inline void TrimProcessHeap() noexcept {
#if defined(COHAVORA_HAS_MIMALLOC)
    mi_collect(true);
#elif defined(__linux__) && defined(__GLIBC__)
    malloc_trim(0);
#endif
}

} // namespace cohavora::platform
