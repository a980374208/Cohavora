// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <memory>
#include <utility>

namespace livekit::detail {

// Preserves native C++20 std::atomic<std::shared_ptr<T>> on toolchains that
// provide __cpp_lib_atomic_shared_ptr (MSVC, libstdc++) and falls back to
// std::atomic_load_explicit / std::atomic_store_explicit on Clang libc++
// (Android NDK / OHOS / Apple).
template <typename T>
class AtomicSharedPtr {
public:
    AtomicSharedPtr() noexcept = default;
    explicit AtomicSharedPtr(std::shared_ptr<T> desired) noexcept
        : slot_(std::move(desired)) {}

    AtomicSharedPtr(const AtomicSharedPtr&) = delete;
    AtomicSharedPtr& operator=(const AtomicSharedPtr&) = delete;

    std::shared_ptr<T> load(
            std::memory_order order = std::memory_order_seq_cst) const noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return slot_.load(order);
#else
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
        return std::atomic_load_explicit(&slot_, order);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#endif
    }

    void store(std::shared_ptr<T> desired,
               std::memory_order order = std::memory_order_seq_cst) noexcept {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        slot_.store(std::move(desired), order);
#else
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
        std::atomic_store_explicit(&slot_, std::move(desired), order);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#endif
    }

private:
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
    std::atomic<std::shared_ptr<T>> slot_;
#else
    std::shared_ptr<T> slot_;
#endif
};

}  // namespace livekit::detail
