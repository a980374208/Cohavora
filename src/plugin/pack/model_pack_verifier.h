// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_plugin_api.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::plugin {

struct VerifiedPackAsset {
    std::string rel_path;
    std::uint64_t byte_size = 0;
    std::array<std::uint8_t, 32> sha256{};
    // Archive metadata for ZIP-backed .chvpack (zero-copy STORE mmap or DEFLATE).
    std::uint64_t local_header_offset = 0;
    std::uint64_t data_offset = 0;
    std::uint64_t compressed_size = 0;
    std::uint16_t compression_method = 0;
};

// Compact verified pack descriptor.
// Heap Guard: retains ONLY 32-byte binary SHA-256 digests and asset metadata;
// raw manifest.json text is NEVER retained after verification.
struct VerifiedPackDigest {
    std::string pack_id;
    std::string version;
    std::string capability;
    std::string license;
    std::string source_path;
    bool is_archive = false;
    bool signature_verified = false;
    std::array<std::uint8_t, 32> manifest_sha256{};
    std::vector<VerifiedPackAsset> assets;
};

struct PackVerifyResult {
    cohavora_plugin_result code = COHAVORA_PLUGIN_INTERNAL_ERROR;
    std::string error_code;
    VerifiedPackDigest digest;
};

// Pure Ed25519 + SHA-256 verifier for .chvpack archives and directory packs.
class ModelPackVerifier final {
public:
    static constexpr std::size_t kMaxManifestBytes = 256 * 1024;
    static constexpr std::uint64_t kMaxAssetBytes = 128ULL * 1024ULL * 1024ULL;

    static bool ComputeSha256(
        const std::uint8_t* data,
        std::size_t len,
        std::array<std::uint8_t, 32>& out_digest) noexcept;

    static bool VerifyEd25519(
        const std::uint8_t* payload,
        std::size_t payload_len,
        const std::uint8_t* signature_64,
        std::size_t sig_len,
        const std::array<std::uint8_t, 32>& public_key) noexcept;

    static bool IsSafeRelativeAssetPath(std::string_view rel_path) noexcept;

    static bool DecodeHexSha256(
        std::string_view hex,
        std::array<std::uint8_t, 32>& out_digest) noexcept;

    static bool DecodeHexPublicKey(
        std::string_view hex,
        std::array<std::uint8_t, 32>& out_pubkey) noexcept;

    // Verifies a .chvpack ZIP file or directory pack against one or more trusted
    // 32-byte Ed25519 public keys. If trusted_public_keys is empty or
    // require_signature is false, unsigned packs may pass when not forbidden by
    // E2EE/signature policy; manifest SHA-256 and all asset SHA-256 digests are
    // ALWAYS verified.
    static PackVerifyResult VerifyPack(
        const std::string& pack_path,
        const std::vector<std::array<std::uint8_t, 32>>& trusted_public_keys,
        bool require_signature);

    // Reads and SHA-256 verifies a single asset from an already-verified pack.
    static cohavora_plugin_result ReadVerifiedAsset(
        const VerifiedPackDigest& pack,
        std::string_view rel_path,
        std::vector<std::uint8_t>& out_bytes,
        std::string* out_error = nullptr);

    // Deterministic offline helper for generating a self-signed STORE .chvpack
    // ZIP archive (manifest.json + 64B Ed25519 manifest.sig + asset payloads)
    // from an Ed25519 32-byte seed. Useful for offline baseline benchmarks & tests.
    struct BaselinePackAssetInput {
        std::string rel_path;
        std::vector<std::uint8_t> bytes;
    };

    static bool CreateSignedChvpackFromSeed(
        const std::string& output_chvpack_path,
        const std::string& pack_id,
        const std::string& version,
        const std::string& capability,
        const std::vector<BaselinePackAssetInput>& assets,
        const std::array<std::uint8_t, 32>& ed25519_seed,
        std::array<std::uint8_t, 32>& out_public_key);
};

} // namespace cohavora::plugin
