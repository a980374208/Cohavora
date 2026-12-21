// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/pack/model_pack_manager.h"

#include <algorithm>
#include <filesystem>
#include <limits>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

struct ModelPackManager::MappedFileSlice {
    const std::uint8_t* base = nullptr;
    std::size_t mapped_len = 0;
    std::size_t slice_offset = 0;
    std::size_t slice_size = 0;
#if defined(_WIN32)
    HANDLE file_handle = INVALID_HANDLE_VALUE;
    HANDLE mapping_handle = nullptr;
#endif

    ~MappedFileSlice() {
#if defined(_WIN32)
        if (base) {
            UnmapViewOfFile(base);
            base = nullptr;
        }
        if (mapping_handle) {
            CloseHandle(mapping_handle);
            mapping_handle = nullptr;
        }
        if (file_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(file_handle);
            file_handle = INVALID_HANDLE_VALUE;
        }
#else
        if (base && mapped_len > 0) {
            munmap(const_cast<std::uint8_t*>(base), mapped_len);
            base = nullptr;
        }
#endif
    }

    const std::uint8_t* data() const noexcept {
        return base ? (base + slice_offset) : nullptr;
    }

    std::size_t size() const noexcept {
        return slice_size;
    }

    static std::shared_ptr<const MappedFileSlice> Create(
        const std::filesystem::path& path,
        std::uint64_t offset,
        std::uint64_t length) noexcept {
        if (length == 0) {
            return {};
        }
        std::error_code ec;
        if (std::filesystem::is_symlink(path, ec) || ec ||
            !std::filesystem::is_regular_file(path, ec) || ec) {
            return {};
        }
        const std::uint64_t fsize = std::filesystem::file_size(path, ec);
        if (ec || fsize == 0 || offset > fsize || length > (fsize - offset)) {
            return {};
        }
        auto slice = std::make_shared<MappedFileSlice>();
#if defined(_WIN32)
        const std::wstring wpath = path.wstring();
        slice->file_handle = CreateFileW(
            wpath.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (slice->file_handle == INVALID_HANDLE_VALUE) {
            return {};
        }
        LARGE_INTEGER file_size_li{};
        if (!GetFileSizeEx(slice->file_handle, &file_size_li) || file_size_li.QuadPart <= 0) {
            return {};
        }
        const std::uint64_t actual_fsize = static_cast<std::uint64_t>(file_size_li.QuadPart);
        if (offset > actual_fsize || length > (actual_fsize - offset) ||
            actual_fsize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
            return {};
        }
        slice->mapping_handle = CreateFileMappingW(
            slice->file_handle, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!slice->mapping_handle) {
            return {};
        }
        void* view = MapViewOfFile(slice->mapping_handle, FILE_MAP_READ, 0, 0, 0);
        if (!view) {
            return {};
        }
        slice->base = static_cast<const std::uint8_t*>(view);
        slice->mapped_len = static_cast<std::size_t>(actual_fsize);
        slice->slice_offset = static_cast<std::size_t>(offset);
        slice->slice_size = static_cast<std::size_t>(length);
        return slice;
#else
        const std::string pstr = PathToUtf8(path);
        const int fd = ::open(pstr.c_str(), O_RDONLY);
        if (fd < 0) {
            return {};
        }
        struct stat st{};
        if (::fstat(fd, &st) != 0 || st.st_size <= 0) {
            ::close(fd);
            return {};
        }
        const std::uint64_t actual_fsize = static_cast<std::uint64_t>(st.st_size);
        if (offset > actual_fsize || length > (actual_fsize - offset) ||
            actual_fsize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
            ::close(fd);
            return {};
        }
        void* view = ::mmap(nullptr, static_cast<std::size_t>(actual_fsize), PROT_READ, MAP_PRIVATE, fd, 0);
        ::close(fd);
        if (view == MAP_FAILED || !view) {
            return {};
        }
        slice->base = static_cast<const std::uint8_t*>(view);
        slice->mapped_len = static_cast<std::size_t>(actual_fsize);
        slice->slice_offset = static_cast<std::size_t>(offset);
        slice->slice_size = static_cast<std::size_t>(length);
        return slice;
#endif
    }
};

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
    VerifiedPackAsset target_asset;
    std::array<std::uint8_t, 32> expected_sha{};
    std::shared_ptr<const std::vector<std::uint8_t>> cached_bytes;
    std::shared_ptr<const MappedFileSlice> cached_mapped;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto* pack = FindPackLocked(pack_id);
        if (!pack) {
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        bool found_asset = false;
        for (const auto& a : pack->assets) {
            if (a.rel_path == asset_rel_path) {
                target_asset = a;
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
                c.sha256 == expected_sha && (c.mapped || c.bytes)) {
                cached_mapped = c.mapped;
                cached_bytes = c.bytes;
                break;
            }
        }
        if (!cached_mapped && !cached_bytes) {
            pack_copy = *pack;
        }
    }

    if (!cached_mapped && !cached_bytes) {
        // Zero-copy OS mmap path for directory packs and uncompressed ZIP STORE .chvpack assets.
        if (target_asset.byte_size > 0) {
            std::shared_ptr<const MappedFileSlice> mapped_try;
            const auto src_path = Utf8ToPath(pack_copy.source_path);
            if (!pack_copy.is_archive) {
                mapped_try = MappedFileSlice::Create(
                    src_path / Utf8ToPath(target_asset.rel_path), 0, target_asset.byte_size);
            } else if (target_asset.compression_method == 0 && target_asset.data_offset > 0) {
                mapped_try = MappedFileSlice::Create(
                    src_path, target_asset.data_offset, target_asset.byte_size);
            }
            if (mapped_try && mapped_try->data() && mapped_try->size() == target_asset.byte_size) {
                std::array<std::uint8_t, 32> actual_sha{};
                if (ModelPackVerifier::ComputeSha256(mapped_try->data(), mapped_try->size(), actual_sha) &&
                    actual_sha == expected_sha) {
                    cached_mapped = std::move(mapped_try);
                } else {
                    return COHAVORA_PLUGIN_VERIFY_FAILED;
                }
            }
        }

        if (!cached_mapped) {
            auto loaded = std::make_shared<std::vector<std::uint8_t>>();
            const cohavora_plugin_result rc =
                ModelPackVerifier::ReadVerifiedAsset(pack_copy, asset_rel_path, *loaded);
            if (rc != COHAVORA_PLUGIN_OK) {
                return rc;
            }
            cached_bytes = std::move(loaded);
        }

        std::lock_guard<std::mutex> lock(mutex_);
        // Re-check cache after I/O.
        bool already = false;
        for (auto& c : cached_assets_) {
            if (c.pack_id == pack_id && c.rel_path == asset_rel_path) {
                c.sha256 = expected_sha;
                c.bytes = cached_bytes;
                c.mapped = cached_mapped;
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
                cached_mapped,
            });
        }
    }

    auto* lease = new PackAssetLeaseHandle{
        pack_id,
        asset_rel_path,
        cached_bytes,
        cached_mapped,
        cached_mapped != nullptr,
    };
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++active_leases_;
    }
    if (cached_mapped) {
        *out_bytes = cached_mapped->data();
        *out_len = cached_mapped->size();
    } else {
        *out_bytes = cached_bytes->empty() ? nullptr : cached_bytes->data();
        *out_len = cached_bytes->size();
    }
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

PackAssetLeaseHandle* ModelPackManager::RetainLeaseForBuffer(
    const std::uint8_t* data,
    std::size_t len) {
    if (!data || len == 0) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& c : cached_assets_) {
        if (c.mapped && c.mapped->data() == data && c.mapped->size() == len) {
            auto* lease = new PackAssetLeaseHandle{
                c.pack_id,
                c.rel_path,
                c.bytes,
                c.mapped,
                true,
            };
            ++active_leases_;
            return lease;
        }
        if (c.bytes && !c.bytes->empty() && c.bytes->data() == data && c.bytes->size() == len) {
            auto* lease = new PackAssetLeaseHandle{
                c.pack_id,
                c.rel_path,
                c.bytes,
                nullptr,
                false,
            };
            ++active_leases_;
            return lease;
        }
    }
    return nullptr;
}

void ModelPackManager::SetAssetDecryptCallback(PackAssetDecryptFn decrypt_fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    decrypt_fn_ = std::move(decrypt_fn);
}

void ModelPackManager::SetPackDownloadCallback(PackDownloadFn download_fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    download_fn_ = std::move(download_fn);
    download_cancelable_fn_ = {};
}

void ModelPackManager::SetPackDownloadCancelableCallback(PackDownloadCancelableFn download_fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    download_cancelable_fn_ = std::move(download_fn);
    download_fn_ = {};
}

bool ModelPackManager::HasPackDownloadCallback() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<bool>(download_cancelable_fn_) || static_cast<bool>(download_fn_);
}

cohavora_plugin_result ModelPackManager::EnsurePackAvailable(
    const std::string& pack_id,
    const std::string& download_url,
    const std::string& dest_path,
    bool require_signature,
    std::string* out_error_code,
    const std::atomic<bool>* cancel_flag) {
    if (pack_id.empty() || dest_path.empty()) {
        if (out_error_code) *out_error_code = "invalid_arg";
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    auto is_cancelled = [cancel_flag]() noexcept -> bool {
        return cancel_flag && cancel_flag->load(std::memory_order_acquire);
    };
    if (is_cancelled()) {
        if (out_error_code) *out_error_code = "pack_download_cancelled";
        return COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    if (HasVerifiedPack(pack_id, require_signature)) {
        if (out_error_code) out_error_code->clear();
        return COHAVORA_PLUGIN_OK;
    }

    auto run_download = [&]() -> cohavora_plugin_result {
        if (download_url.empty()) {
            if (out_error_code) *out_error_code = "pack_missing_no_url";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        if (is_cancelled()) {
            if (out_error_code) *out_error_code = "pack_download_cancelled";
            return COHAVORA_PLUGIN_INTERNAL_ERROR;
        }
        PackDownloadCancelableFn cancelable_fn;
        PackDownloadFn legacy_fn;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            cancelable_fn = download_cancelable_fn_;
            legacy_fn = download_fn_;
        }
        if (!cancelable_fn && !legacy_fn) {
            if (out_error_code) *out_error_code = "download_callback_unset";
            return COHAVORA_PLUGIN_UNSUPPORTED;
        }
        std::string dl_err;
        const bool ok = cancelable_fn
            ? cancelable_fn(download_url, dest_path, cancel_flag, &dl_err)
            : legacy_fn(download_url, dest_path, &dl_err);
        if (!ok) {
            if (out_error_code) {
                *out_error_code = dl_err.empty()
                    ? (is_cancelled() ? std::string("pack_download_cancelled")
                                      : std::string("pack_download_failed"))
                    : dl_err;
            }
            return COHAVORA_PLUGIN_INTERNAL_ERROR;
        }
        return COHAVORA_PLUGIN_OK;
    };

    std::error_code ec;
    const auto local_path = Utf8ToPath(dest_path);
    const bool existed_initially = std::filesystem::exists(local_path, ec) && !ec;
    if (!existed_initially) {
        const cohavora_plugin_result dl_rc = run_download();
        if (dl_rc != COHAVORA_PLUGIN_OK) {
            return dl_rc;
        }
    }

    auto try_import = [&](std::string* imported_id_out, std::string* err_out) -> cohavora_plugin_result {
        const cohavora_plugin_result import_rc =
            ImportPack(dest_path, require_signature, imported_id_out, err_out);
        if (import_rc != COHAVORA_PLUGIN_OK) {
            return import_rc;
        }
        if (*imported_id_out != pack_id) {
            if (err_out) *err_out = "pack_id_mismatch";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        return COHAVORA_PLUGIN_OK;
    };

    std::string imported_id;
    cohavora_plugin_result rc = try_import(&imported_id, out_error_code);
    if (rc == COHAVORA_PLUGIN_OK) {
        return COHAVORA_PLUGIN_OK;
    }

    // Retry ONCE only when a pre-existing local file failed import/verification and a
    // download URL is configured (never delete bundled offline packs with empty URL).
    if (existed_initially && !download_url.empty() && !is_cancelled() &&
        HasPackDownloadCallback()) {
        std::error_code type_ec;
        const bool removable_file =
            std::filesystem::is_regular_file(local_path, type_ec) ||
            std::filesystem::is_symlink(local_path, type_ec);
        if (removable_file && !type_ec) {
            std::error_code rm_ec;
            std::filesystem::remove(local_path, rm_ec);
            if (!rm_ec) {
                const cohavora_plugin_result dl_rc = run_download();
                if (dl_rc != COHAVORA_PLUGIN_OK) {
                    return dl_rc;
                }
                imported_id.clear();
                rc = try_import(&imported_id, out_error_code);
            }
        }
    }
    return rc;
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
