// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <asio/ssl/context.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace livekit::ohos {

// Optional host-provided X.509 chain verifier invoked after (or in place of) system CA checks.
// Returns true if trusted, false to fail closed.
using OhosHostCertVerifierFn = std::function<bool(
    const char* host,
    const std::vector<std::vector<uint8_t>>& der_chain,
    int32_t openssl_preverify_ok,
    int32_t openssl_verify_error)>;

void SetOhosHostCertVerifier(OhosHostCertVerifierFn verifier);
OhosHostCertVerifierFn GetOhosHostCertVerifier();

// Controls whether OHOS user-installed CA certificates (/data/certificates/user_cacerts*)
// are included during dynamic TLS verification.
void SetOhosTrustUserCa(bool trusted);
bool GetOhosTrustUserCa();

// Loads HarmonyOS system CA certificates from /etc/ssl/certs/cacert.pem,
// /etc/ssl/certs/ca-certificates.crt, and /system/etc/security/certificates/
// into `ssl_ctx`, plus attaches any host verifier registered above.
bool LoadOhosSystemCertificates(asio::ssl::context& ssl_ctx);

// Builds a PEM-encoded system CA bundle up to `max_bytes` (0 = unlimited)
// suitable for passing via cohavora_tls_trust_config(COHAVORA_TLS_TRUST_PEM_BUNDLE).
std::string CollectOhosSystemCaPemBundle(std::size_t max_bytes = 2 * 1024 * 1024);

// Registers the default HarmonyOS TlsTrustPolicyFn on livekit::SetTlsTrustPolicy().
void RegisterOhosTlsTrustBridge();

} // namespace livekit::ohos
