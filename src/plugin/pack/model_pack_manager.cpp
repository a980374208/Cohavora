// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/pack/model_pack_manager.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace cohavora::plugin {
namespace {

// Official Cohavora release Ed25519 public key (matching CohavoraUpdates.cmake).
constexpr const char* kOfficialReleasePubKeyHex =
    "20cdd8328dd6f7ddc2842be3897176b2803e9b3b7ebd71da6c8ce4fbaeb13e42";

std::filesystem::path Utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8.data()),
        reinterpret_cast<const char8_t*>(utf8.data() + utf8.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool HasParentTraversal(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == "..") {
            return true;
        }
    }
    return false;
}

} // namespace

ModelPackManager& ModelPackManager::Instance() {
    static auto* const inst = new ModelPackManager();
    return *inst;
}

ModelPackManager::ModelPackManager() {
    std::array<std::uint8_t, 32> official{};
    if (ModelPackVerifier::DecodeHexPublicKey(kOfficialReleasePubKeyHex, official)) {
        trusted_keys_.push_back(official);
    }
}

void ModelPackManager::AddTrustedPublicKey(const std::array<std::uint8_t, 32>& pubkey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::find(trusted_keys_.begin(), trusted_keys_.end(), pubkey) != trusted_keys_.end()) {
        return;
    }
    if (trusted_keys_.size() >= kMaxTrustedKeys) {
        trusted_keys_.erase(trusted_keys_.begin() + 1); // preserve slot 0 official key
    }
    trusted_keys_.push_back(pubkey);
}

bool ModelPackManager::AddTrustedPublicKeyHex(std::string_view hex_pubkey) {
    std::array<std::uint8_t, 32> pubkey{};
    if (!ModelPackVerifier::DecodeHexPublicKey(hex_pubkey, pubkey)) {
        return false;
    }
    AddTrustedPublicKey(pubkey);
    return true;
}

void ModelPackManager::ClearNonBuiltinTrustedKeys() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (trusted_keys_.size() > 1) {
        trusted_keys_.resize(1);
    }
}

cohavora_plugin_result ModelPackManager::RegisterPackDirectory(
    const std::string& dir_path,
    bool require_signature) {
    if (dir_path.empty()) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    const std::filesystem::path dir = Utf8ToPath(dir_path);
    if (HasParentTraversal(dir)) {
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || ec ||
        std::filesystem::is_symlink(dir, ec) || ec ||
        !std::filesystem::is_directory(dir, ec) || ec) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }

    bool any_loaded = false;
    for (std::filesystem::directory_iterator it(dir, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec) || ec) {
            continue;
        }
        const auto p = it->path();
        if (it->is_regular_file(ec) && p.extension() == ".chvpack") {
            if (ImportPack(PathToUtf8(p), require_signature) == COHAVORA_PLUGIN_OK) {
                any_loaded = true;
            }
        } else if (it->is_directory(ec) &&
                   std::filesystem::exists(p / "manifest.json", ec) && !ec) {
            if (ImportPack(PathToUtf8(p), require_signature) == COHAVORA_PLUGIN_OK) {
                any_loaded = true;
            }
        }
    }
    (void)any_loaded;
    return ec ? COHAVORA_PLUGIN_INTERNAL_ERROR : COHAVORA_PLUGIN_OK;
}

cohavora_plugin_result ModelPackManager::ImportPack(
    const std::string& pack_path,
    bool require_signature,
    std::string* out_pack_id,
    std::string* out_error_code) {
    std::vector<std::array<std::uint8_t, 32>> keys_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        keys_copy = trusted_keys_;
    }

    PackVerifyResult res = ModelPackVerifier::VerifyPack(pack_path, keys_copy, require_signature);
    if (res.code != COHAVORA_PLUGIN_OK) {
        if (out_error_code) {
            *out_error_code = res.error_code;
        }
        return res.code;
    }

    if (out_pack_id) {
        *out_pack_id = res.digest.pack_id;
    }
    if (out_error_code) {
        out_error_code->clear();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    UpsertPackLocked(std::move(res.digest));
    return COHAVORA_PLUGIN_OK;
}

bool ModelPackManager::HasVerifiedPack(const std::string& pack_id, bool require_signed) const {
    if (pack_id.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* pack = FindPackLocked(pack_id);
    if (!pack) {
        return false;
    }
    return !require_signed || pack->signature_verified;
}

std::vector<VerifiedPackDigest> ModelPackManager::ListVerifiedPacks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return packs_;
}

cohavora_plugin_result ModelPackManager::OpenAsset(
    const std::string& pack_id,
    const std::string& asset_rel_path,
    const std::uint8_t** out_bytes,
    std::size_t* out_len,
    PackAssetLeaseHandle** out_lease) {
    if (pack_id.empty() || asset_rel_path.empty() || !out_bytes || !out_len || !out_lease) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    *out_bytes = nullptr;
    *out_len = 0;
    *out_lease = nullptr;

    VerifiedPackDigest pack_copy;
    std::array<std::uint8_t, 32> expected_sha{};
    std::shared_ptr<const std::vector<std::uint8_t>> cached_bytes;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto* pack = FindPackLocked(pack_id);
        if (!pack) {
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        bool found_asset = false;
        for (const auto& a : pack->assets) {
            if (a.rel_path == asset_rel_path) {
                expected_sha = a.sha256;
                found_asset = true;
                break;
            }
        }
        if (!found_asset) {
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        for (const auto& c : cached_assets_) {
            if (c.pack_id == pack_id && c.rel_path == asset_rel_path &&
                c.sha256 == expected_sha && c.bytes) {
                cached_bytes = c.bytes;
                break;
            }
        }
        if (!cached_bytes) {
            pack_copy = *pack;
        }
    }

    if (!cached_bytes) {
        auto loaded = std::make_shared<std::vector<std::uint8_t>>();
        const cohavora_plugin_result rc =
            ModelPackVerifier::ReadVerifiedAsset(pack_copy, asset_rel_path, *loaded);
        if (rc != COHAVORA_PLUGIN_OK) {
            return rc;
        }
        cached_bytes = std::move(loaded);

        std::lock_guard<std::mutex> lock(mutex_);
        // Re-check cache after I/O.
        bool already = false;
        for (auto& c : cached_assets_) {
            if (c.pack_id == pack_id && c.rel_path == asset_rel_path) {
                c.sha256 = expected_sha;
                c.bytes = cached_bytes;
                already = true;
                break;
            }
        }
        if (!already) {
            if (cached_assets_.size() >= kMaxCachedAssets) {
                cached_assets_.erase(cached_assets_.begin());
            }
            cached_assets_.push_back(CachedAssetBytes{
                pack_id,
                asset_rel_path,
                expected_sha,
                cached_bytes,
            });
        }
    }

    auto* lease = new PackAssetLeaseHandle{pack_id, asset_rel_path, cached_bytes};
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++active_leases_;
    }
    *out_bytes = cached_bytes->empty() ? nullptr : cached_bytes->data();
    *out_len = cached_bytes->size();
    *out_lease = lease;
    return COHAVORA_PLUGIN_OK;
}

void ModelPackManager::CloseAsset(PackAssetLeaseHandle* lease) {
    if (!lease) {
        return;
    }
    delete lease;
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_leases_ > 0) {
        --active_leases_;
    }
    if (active_leases_ == 0) {
        lease_cv_.notify_all();
    }
}

void ModelPackManager::SetAssetDecryptCallback(PackAssetDecryptFn decrypt_fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    decrypt_fn_ = std::move(decrypt_fn);
}

cohavora_plugin_result ModelPackManager::DecryptAsset(
    const char* pack_id,
    const char* asset_rel_path,
    const std::uint8_t* cipher,
    std::size_t cipher_len,
    std::uint8_t* out_plain,
    std::size_t out_cap,
    std::size_t* out_len) const {
    PackAssetDecryptFn fn;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        fn = decrypt_fn_;
    }
    if (!fn) {
        return COHAVORA_PLUGIN_UNSUPPORTED;
    }
    return fn(pack_id, asset_rel_path, cipher, cipher_len, out_plain, out_cap, out_len);
}

std::size_t ModelPackManager::ActiveLeaseCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_leases_;
}

void ModelPackManager::WaitForAllLeasesAndClear() {
    std::unique_lock<std::mutex> lock(mutex_);
    lease_cv_.wait(lock, [this] { return active_leases_ == 0; });
    std::vector<CachedAssetBytes>{}.swap(cached_assets_);
    std::vector<VerifiedPackDigest>{}.swap(packs_);
}

void ModelPackManager::ClearAssetCacheAndShrink() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CachedAssetBytes>{}.swap(cached_assets_);
}

const VerifiedPackDigest* ModelPackManager::FindPackLocked(const std::string& pack_id) const {
    for (const auto& p : packs_) {
        if (p.pack_id == pack_id) {
            return &p;
        }
    }
    return nullptr;
}

void ModelPackManager::UpsertPackLocked(VerifiedPackDigest digest) {
    for (auto& p : packs_) {
        if (p.pack_id == digest.pack_id) {
            p = std::move(digest);
            // Invalidate stale cached asset bytes for this pack.
            cached_assets_.erase(
                std::remove_if(cached_assets_.begin(), cached_assets_.end(),
                    [&](const CachedAssetBytes& c) { return c.pack_id == p.pack_id; }),
                cached_assets_.end());
            return;
        }
    }
    if (packs_.size() >= kMaxCachedPacks) {
        packs_.erase(packs_.begin());
    }
    packs_.push_back(std::move(digest));
}

} // namespace cohavora::plugin
