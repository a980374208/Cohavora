// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "kernel/kernel_runtime.h"

#include "rtc/webrtc_manager.h"

#include <mutex>
#include <atomic>
#include <utility>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace livekit {
namespace {

struct KernelPolicyState {
    std::mutex mutex;
    std::optional<ClientPlatformIdentity> custom_identity;
    TlsTrustPolicyFn tls_trust_policy;
};

KernelPolicyState& PolicyState() {
    static auto* const state = new KernelPolicyState();
    return *state;
}

std::atomic_size_t active_leases{0};

} // namespace

ClientPlatformIdentity DefaultClientPlatformIdentity() {
#if defined(_WIN32)
    return {"windows", "10.0", "PC"};
#elif defined(__ANDROID__)
    return {"android", "unknown", "Android"};
#elif defined(__OHOS__)
    return {"harmonyos", "unknown", "HarmonyOS"};
#elif defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return {"ios", "unknown", "iPhone"};
#else
    return {"macos", "unknown", "Mac"};
#endif
#elif defined(__linux__)
    return {"linux", "unknown", "PC"};
#else
    return {"unknown", "unknown", "unknown"};
#endif
}

void SetClientPlatformIdentity(ClientPlatformIdentity identity) {
    auto& state = PolicyState();
    std::lock_guard lock(state.mutex);
    state.custom_identity = std::move(identity);
}

ClientPlatformIdentity GetClientPlatformIdentity() {
    auto& state = PolicyState();
    std::lock_guard lock(state.mutex);
    if (state.custom_identity) {
        return *state.custom_identity;
    }
    return DefaultClientPlatformIdentity();
}

void SetTlsTrustPolicy(TlsTrustPolicyFn policy) {
    auto& state = PolicyState();
    std::lock_guard lock(state.mutex);
    state.tls_trust_policy = std::move(policy);
}

TlsTrustPolicyFn GetTlsTrustPolicy() {
    auto& state = PolicyState();
    std::lock_guard lock(state.mutex);
    return state.tls_trust_policy;
}

std::shared_ptr<KernelRuntime> KernelRuntime::Acquire(const KernelRuntimeConfig& config) {
    auto lease = std::shared_ptr<KernelRuntime>(new KernelRuntime());
    lease->tls_policy_ = config.tls_trust_policy;
    if (config.initialize_webrtc) {
        if (!WebRTCManager::Instance().AcquireRuntimeLease()) return nullptr;
        lease->owns_webrtc_lease_ = true;
    }

    if (config.platform_identity) {
        SetClientPlatformIdentity(*config.platform_identity);
    }
    if (config.audio_filter_discovery_policy) {
        SetAudioFilterPluginDiscoveryPolicy(*config.audio_filter_discovery_policy);
    }

    ++active_leases;
    lease->registered_ = true;
    return lease;
}

std::size_t KernelRuntime::ActiveLeaseCount() noexcept {
    return active_leases.load();
}

KernelRuntime::~KernelRuntime() {
    if (owns_webrtc_lease_) WebRTCManager::Instance().ReleaseRuntimeLease();
    if (registered_) --active_leases;
}

namespace detail {

std::shared_ptr<void> AcquireTrackRtcRuntime() {
    return KernelRuntime::Acquire();
}

} // namespace detail

} // namespace livekit
