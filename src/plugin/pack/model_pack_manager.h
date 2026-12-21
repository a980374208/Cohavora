// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_plugin_api.h"
#include "src/plugin/pack/model_pack_verifier.h"

#include <array>
#include <atomic>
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
    std::shared_ptr<const void> mapped_owner;
    bool is_memory_mapped = false;
};

using PackDownloadFn = std::function<bool(
    const std::string& download_url,
    const std::string& dest_path,
    std::string* out_error)>;

using PackDownloadCancelableFn = std::function<bool(
    const std::string& download_url,
    const std::string& dest_path,
    const std::atomic<bool>* cancel_flag,
    std::string* out_error)>;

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

    // Acquires an additional ref-counted lease for a buffer previously returned by OpenAsset
    // while it remains pinned in the cache. Returns nullptr for non-pack buffers.
    PackAssetLeaseHandle* RetainLeaseForBuffer(const std::uint8_t* data, std::size_t len);

    void SetAssetDecryptCallback(PackAssetDecryptFn decrypt_fn);
    void SetPackDownloadCallback(PackDownloadFn download_fn);
    void SetPackDownloadCancelableCallback(PackDownloadCancelableFn download_fn);
    [[nodiscard]] bool HasPackDownloadCallback() const;

    // Ensures a verified model pack (e.g. Sherpa-ONNX ASR voice pack) is available locally.
    // If absent, invokes the registered download callback to stage the pack and verifies
    // Ed25519 signature + SHA-256 digests via ImportPack before exposing it for mmap loading.
    // If a pre-existing local file fails verification and download_url is non-empty, deletes
    // and retries download at most once.
    cohavora_plugin_result EnsurePackAvailable(
        const std::string& pack_id,
        const std::string& download_url,
        const std::string& dest_path,
        bool require_signature,
        std::string* out_error_code = nullptr,
        const std::atomic<bool>* cancel_flag = nullptr);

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
    struct MappedFileSlice;

    struct CachedAssetBytes {
        std::string pack_id;
        std::string rel_path;
        std::array<std::uint8_t, 32> sha256{};
        std::shared_ptr<const std::vector<std::uint8_t>> bytes;
        std::shared_ptr<const MappedFileSlice> mapped;
    };

    const VerifiedPackDigest* FindPackLocked(const std::string& pack_id) const;
    void UpsertPackLocked(VerifiedPackDigest digest);

    mutable std::mutex mutex_;
    std::condition_variable lease_cv_;
    std::vector<std::array<std::uint8_t, 32>> trusted_keys_;
    std::vector<VerifiedPackDigest> packs_;
    std::vector<CachedAssetBytes> cached_assets_;
    PackAssetDecryptFn decrypt_fn_;
    PackDownloadFn download_fn_;
    PackDownloadCancelableFn download_cancelable_fn_;
    std::size_t active_leases_ = 0;
};

} // namespace cohavora::plugin
