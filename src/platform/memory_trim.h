// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>

#if defined(COHAVORA_HAS_MIMALLOC)
#include <mimalloc.h>
#endif
#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

namespace cohavora::platform {

inline std::atomic<void (*)() noexcept>& ProcessHeapTrimHook() noexcept {
    static std::atomic<void (*)() noexcept> hook{nullptr};
    return hook;
}

inline void InitializeAllocatorRuntime() noexcept {
#if defined(COHAVORA_HAS_MIMALLOC)
    (void)mi_version();
    ProcessHeapTrimHook().store(+[]() noexcept { mi_collect(true); }, std::memory_order_release);
#endif
}

inline void TrimProcessHeap() noexcept {
    if (const auto hook = ProcessHeapTrimHook().load(std::memory_order_acquire)) {
        hook();
        return;
    }
#if defined(COHAVORA_HAS_MIMALLOC)
    mi_collect(true);
#elif defined(__linux__) && defined(__GLIBC__)
    malloc_trim(0);
#endif
}

} // namespace cohavora::platform
