// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cohavora::update {

struct HapVerifyPolicy {
    std::int64_t expected_size = 0;
    std::string expected_sha256_hex;
    std::string expected_signer_sha256_hex;
    std::string expected_bundle_name;
    std::string expected_version_name;
    std::int64_t expected_version_code = 0;
    std::int64_t min_installed_version_code = 0;
    std::string expected_abi;
    bool require_signing_block = true;
    std::uint32_t max_zip_entries = 16384u;
    std::uint64_t max_total_uncompressed_bytes = 4ULL * 1024ULL * 1024ULL * 1024ULL;
    std::size_t max_metadata_entry_bytes = 1024u * 1024u;
};

struct HapVerifiedMetadata {
    std::string bundle_name;
    std::int64_t version_code = 0;
    std::string version_name;
    std::int64_t file_size = 0;
    std::string sha256_hex;
    std::string signer_sha256_hex;
    bool has_signing_block = false;
    std::uint32_t zip_entry_count = 0;
    std::uint64_t total_uncompressed_bytes = 0;
};

// Verifies a downloaded HarmonyOS HAP archive directly from a read-only handle/fd
// without full-archive extraction: enforces exact file size, streaming SHA-256,
// OHOS/HAP signing block presence, bounded ZIP Central Directory resource budgets,
// path-traversal rejection, ABI library check, and bounded inflate of pack.info /
// module.json to verify bundle identity and monotonic versionCode.
[[nodiscard]] bool VerifyHapPackageFile(
    const std::string& file_path,
    const HapVerifyPolicy& policy,
    HapVerifiedMetadata* out_meta = nullptr,
    std::string* out_error = nullptr);

} // namespace cohavora::update
