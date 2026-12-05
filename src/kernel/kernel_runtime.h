// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "media/uplink_noise_suppressor.h"

#include <asio/ssl/context.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace livekit {

struct ClientPlatformIdentity {
    std::string os;
    std::string os_version;
    std::string device_model;
};

ClientPlatformIdentity DefaultClientPlatformIdentity();
void SetClientPlatformIdentity(ClientPlatformIdentity identity);
ClientPlatformIdentity GetClientPlatformIdentity();

// Customizes certificate trust setup on each new SSL_CTX before peer/hostname
// verification runs. Returning false keeps verification fail-closed without
// falling back to default stores. Returning an empty TlsTrustPolicyFn clears
// the override and restores default OS trust behavior.
using TlsTrustPolicyFn = std::function<bool(asio::ssl::context&)>;
void SetTlsTrustPolicy(TlsTrustPolicyFn policy);
TlsTrustPolicyFn GetTlsTrustPolicy();

struct KernelRuntimeConfig {
    std::optional<ClientPlatformIdentity> platform_identity;
    TlsTrustPolicyFn tls_trust_policy;
    std::optional<AudioFilterPluginDiscoveryPolicy> audio_filter_discovery_policy;
    bool initialize_webrtc = true;
};

// Shared process lease for cross-platform kernel initialization/teardown.
// Multiple Room sessions can acquire concurrent leases; WebRTCManager::Deinitialize()
// runs only when the final WebRTC-owning lease is released.
class KernelRuntime final {
public:
    static std::shared_ptr<KernelRuntime> Acquire(const KernelRuntimeConfig& config = {});
    static std::size_t ActiveLeaseCount() noexcept;

    const TlsTrustPolicyFn& tls_policy() const { return tls_policy_; }
    ~KernelRuntime();
    KernelRuntime(const KernelRuntime&) = delete;
    KernelRuntime& operator=(const KernelRuntime&) = delete;

private:
    KernelRuntime() = default;
    bool registered_ = false;
    TlsTrustPolicyFn tls_policy_;
    bool owns_webrtc_lease_ = false;
};

} // namespace livekit
