// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_plugin_api.h"
#include "src/plugin/pack/model_pack_verifier.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cohavora::plugin {

struct PackAssetLeaseHandle {
    std::string pack_id;
    std::string rel_path;
    std::shared_ptr<const std::vector<std::uint8_t>> bytes;
};

using PackAssetDecryptFn = std::function<cohavora_plugin_result(
    const char* pack_id,
    const char* asset_rel_path,
    const std::uint8_t* cipher,
    std::size_t cipher_len,
    std::uint8_t* out_plain,
    std::size_t out_cap,
    std::size_t* out_len)>;

// Manages trusted Ed25519 keys, bounded 32-byte SHA-256 verified pack digest
// cache (never retaining raw manifest JSON), and ref-counted pack asset leases.
class ModelPackManager final {
public:
    static constexpr std::size_t kMaxTrustedKeys = 16;
    static constexpr std::size_t kMaxCachedPacks = 64;
    static constexpr std::size_t kMaxCachedAssets = 32;

    static ModelPackManager& Instance();

    ModelPackManager();
    ~ModelPackManager() = default;
    ModelPackManager(const ModelPackManager&) = delete;
    ModelPackManager& operator=(const ModelPackManager&) = delete;

    void AddTrustedPublicKey(const std::array<std::uint8_t, 32>& pubkey);
    bool AddTrustedPublicKeyHex(std::string_view hex_pubkey);
    void ClearNonBuiltinTrustedKeys();

    // Scans a directory for .chvpack archives and valid directory packs.
    cohavora_plugin_result RegisterPackDirectory(
        const std::string& dir_path,
        bool require_signature = false);

    // Verifies and registers a single .chvpack archive or pack directory.
    cohavora_plugin_result ImportPack(
        const std::string& pack_path,
        bool require_signature,
        std::string* out_pack_id = nullptr,
        std::string* out_error_code = nullptr);

    bool HasVerifiedPack(const std::string& pack_id, bool require_signed = false) const;
    std::vector<VerifiedPackDigest> ListVerifiedPacks() const;

    // Acquires a pinned byte buffer lease for an asset in a verified pack.
    // Re-verifies SHA-256 on load against the cached 32-byte digest.
    cohavora_plugin_result OpenAsset(
        const std::string& pack_id,
        const std::string& asset_rel_path,
        const std::uint8_t** out_bytes,
        std::size_t* out_len,
        PackAssetLeaseHandle** out_lease);

    void CloseAsset(PackAssetLeaseHandle* lease);

    void SetAssetDecryptCallback(PackAssetDecryptFn decrypt_fn);
    cohavora_plugin_result DecryptAsset(
        const char* pack_id,
        const char* asset_rel_path,
        const std::uint8_t* cipher,
        std::size_t cipher_len,
        std::uint8_t* out_plain,
        std::size_t out_cap,
        std::size_t* out_len) const;

    std::size_t ActiveLeaseCount() const noexcept;
    void WaitForAllLeasesAndClear();
    void ClearAssetCacheAndShrink();

private:
    struct CachedAssetBytes {
        std::string pack_id;
        std::string rel_path;
        std::array<std::uint8_t, 32> sha256{};
        std::shared_ptr<const std::vector<std::uint8_t>> bytes;
    };

    const VerifiedPackDigest* FindPackLocked(const std::string& pack_id) const;
    void UpsertPackLocked(VerifiedPackDigest digest);

    mutable std::mutex mutex_;
    std::condition_variable lease_cv_;
    std::vector<std::array<std::uint8_t, 32>> trusted_keys_;
    std::vector<VerifiedPackDigest> packs_;
    std::vector<CachedAssetBytes> cached_assets_;
    PackAssetDecryptFn decrypt_fn_;
    std::size_t active_leases_ = 0;
};

} // namespace cohavora::plugin
