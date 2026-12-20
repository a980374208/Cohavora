// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/pack/model_pack_verifier.h"

#include <nlohmann/json.hpp>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <system_error>
#include <unordered_set>

namespace cohavora::plugin {
namespace {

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

std::uint16_t ReadLe16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           (static_cast<std::uint16_t>(p[1]) << 8);
}

std::uint32_t ReadLe32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

void WriteLe16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}

void WriteLe32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

int HexDigit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string BytesToHex(const std::uint8_t* data, std::size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out[i * 2] = kHex[(data[i] >> 4) & 0xF];
        out[i * 2 + 1] = kHex[data[i] & 0xF];
    }
    return out;
}

struct ZipEntryMeta {
    std::string name;
    std::uint16_t compression_method = 0;
    std::uint32_t crc32 = 0;
    std::uint32_t compressed_size = 0;
    std::uint32_t uncompressed_size = 0;
    std::uint32_t local_header_offset = 0;
};

bool ParseZipCentralDirectory(
    std::ifstream& file,
    std::uint64_t file_size,
    std::vector<ZipEntryMeta>& out_entries) {
    if (file_size < 22) {
        return false;
    }
    const std::uint64_t tail_len = (std::min<std::uint64_t>)(file_size, 65536 + 22);
    std::vector<std::uint8_t> tail(static_cast<std::size_t>(tail_len));
    file.clear();
    file.seekg(static_cast<std::streamoff>(file_size - tail_len), std::ios::beg);
    file.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(tail_len));
    if (!file || static_cast<std::size_t>(file.gcount()) != tail_len) {
        return false;
    }

    std::size_t eocd_pos = std::string::npos;
    for (std::size_t i = tail.size() - 22 + 1; i > 0; --i) {
        const std::size_t idx = i - 1;
        if (tail[idx] == 0x50 && tail[idx + 1] == 0x4B &&
            tail[idx + 2] == 0x05 && tail[idx + 3] == 0x06) {
            const std::uint16_t comment_len = ReadLe16(&tail[idx + 20]);
            if (idx + 22 + comment_len == tail.size()) {
                eocd_pos = idx;
                break;
            }
        }
    }
    if (eocd_pos == std::string::npos) {
        return false;
    }

    const std::uint16_t disk_no = ReadLe16(&tail[eocd_pos + 4]);
    const std::uint16_t cd_disk = ReadLe16(&tail[eocd_pos + 6]);
    const std::uint16_t entry_count_disk = ReadLe16(&tail[eocd_pos + 8]);
    const std::uint16_t entry_count = ReadLe16(&tail[eocd_pos + 10]);
    const std::uint32_t cd_size = ReadLe32(&tail[eocd_pos + 12]);
    const std::uint32_t cd_offset = ReadLe32(&tail[eocd_pos + 16]);

    if (disk_no != 0 || cd_disk != 0 || entry_count_disk != entry_count ||
        entry_count == 0 || entry_count > 1024) {
        return false;
    }
    if (static_cast<std::uint64_t>(cd_offset) + cd_size > file_size ||
        cd_size > 4U * 1024U * 1024U) {
        return false;
    }

    std::vector<std::uint8_t> cd(cd_size);
    file.clear();
    file.seekg(static_cast<std::streamoff>(cd_offset), std::ios::beg);
    file.read(reinterpret_cast<char*>(cd.data()), static_cast<std::streamsize>(cd_size));
    if (!file || static_cast<std::size_t>(file.gcount()) != cd_size) {
        return false;
    }

    out_entries.clear();
    out_entries.reserve(entry_count);
    std::size_t pos = 0;
    for (std::uint16_t i = 0; i < entry_count; ++i) {
        if (pos + 46 > cd.size()) {
            return false;
        }
        if (ReadLe32(&cd[pos]) != 0x02014B50U) {
            return false;
        }
        const std::uint16_t flags = ReadLe16(&cd[pos + 8]);
        if ((flags & 0x0001U) != 0) {
            return false; // Encrypted ZIP entries not allowed; model encryption uses explicit hook.
        }
        const std::uint16_t method = ReadLe16(&cd[pos + 10]);
        const std::uint32_t crc = ReadLe32(&cd[pos + 16]);
        const std::uint32_t comp_size = ReadLe32(&cd[pos + 20]);
        const std::uint32_t uncomp_size = ReadLe32(&cd[pos + 24]);
        const std::uint16_t name_len = ReadLe16(&cd[pos + 28]);
        const std::uint16_t extra_len = ReadLe16(&cd[pos + 30]);
        const std::uint16_t comment_len = ReadLe16(&cd[pos + 32]);
        const std::uint32_t local_off = ReadLe32(&cd[pos + 42]);

        const std::size_t record_end = pos + 46 + name_len + extra_len + comment_len;
        if (record_end > cd.size() || name_len == 0) {
            return false;
        }
        std::string name(reinterpret_cast<const char*>(&cd[pos + 46]), name_len);
        if (method != 0 && method != 8) {
            return false;
        }
        if (uncomp_size > ModelPackVerifier::kMaxAssetBytes ||
            comp_size > ModelPackVerifier::kMaxAssetBytes) {
            return false;
        }
        out_entries.push_back(ZipEntryMeta{
            std::move(name),
            method,
            crc,
            comp_size,
            uncomp_size,
            local_off,
        });
        pos = record_end;
    }
    return true;
}

bool ReadZipEntryPayload(
    std::ifstream& file,
    std::uint64_t file_size,
    const ZipEntryMeta& entry,
    std::uint64_t max_expected_bytes,
    std::vector<std::uint8_t>& out_bytes,
    std::uint64_t* out_data_offset = nullptr) {
    if (static_cast<std::uint64_t>(entry.local_header_offset) + 30 > file_size) {
        return false;
    }
    if (entry.uncompressed_size > max_expected_bytes) {
        return false;
    }
    std::uint8_t lfh[30]{};
    file.clear();
    file.seekg(static_cast<std::streamoff>(entry.local_header_offset), std::ios::beg);
    file.read(reinterpret_cast<char*>(lfh), sizeof(lfh));
    if (!file || file.gcount() != sizeof(lfh)) {
        return false;
    }
    if (ReadLe32(lfh) != 0x04034B50U) {
        return false;
    }
    const std::uint16_t name_len = ReadLe16(lfh + 26);
    const std::uint16_t extra_len = ReadLe16(lfh + 28);
    const std::uint64_t data_offset =
        static_cast<std::uint64_t>(entry.local_header_offset) + 30 + name_len + extra_len;
    if (data_offset + entry.compressed_size > file_size) {
        return false;
    }
    if (out_data_offset) {
        *out_data_offset = data_offset;
    }

    file.clear();
    file.seekg(static_cast<std::streamoff>(data_offset), std::ios::beg);

    if (entry.compression_method == 0) {
        if (entry.compressed_size != entry.uncompressed_size) {
            return false;
        }
        out_bytes.resize(entry.uncompressed_size);
        if (entry.uncompressed_size > 0) {
            file.read(reinterpret_cast<char*>(out_bytes.data()),
                      static_cast<std::streamsize>(entry.uncompressed_size));
            if (!file || static_cast<std::uint32_t>(file.gcount()) != entry.uncompressed_size) {
                out_bytes.clear();
                return false;
            }
        }
    } else if (entry.compression_method == 8) {
        std::vector<std::uint8_t> comp(entry.compressed_size);
        if (entry.compressed_size > 0) {
            file.read(reinterpret_cast<char*>(comp.data()),
                      static_cast<std::streamsize>(entry.compressed_size));
            if (!file || static_cast<std::uint32_t>(file.gcount()) != entry.compressed_size) {
                return false;
            }
        }
        out_bytes.resize(entry.uncompressed_size);
        z_stream zs{};
        zs.next_in = comp.empty() ? nullptr : comp.data();
        zs.avail_in = static_cast<uInt>(comp.size());
        zs.next_out = out_bytes.empty() ? nullptr : out_bytes.data();
        zs.avail_out = static_cast<uInt>(out_bytes.size());
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            out_bytes.clear();
            return false;
        }
        const int rc = inflate(&zs, Z_FINISH);
        const std::size_t produced = zs.total_out;
        inflateEnd(&zs);
        if (rc != Z_STREAM_END || produced != entry.uncompressed_size) {
            out_bytes.clear();
            return false;
        }
    } else {
        return false;
    }

    const uLong actual_crc = crc32(0L, out_bytes.empty() ? nullptr : out_bytes.data(),
                                   static_cast<uInt>(out_bytes.size()));
    if (static_cast<std::uint32_t>(actual_crc) != entry.crc32) {
        out_bytes.clear();
        return false;
    }
    return true;
}

bool ReadRegularFileBounded(
    const std::filesystem::path& path,
    std::uint64_t max_bytes,
    std::vector<std::uint8_t>& out_bytes) {
    std::error_code ec;
    if (std::filesystem::is_symlink(path, ec) || ec ||
        !std::filesystem::is_regular_file(path, ec) || ec) {
        return false;
    }
    const std::uint64_t sz = std::filesystem::file_size(path, ec);
    if (ec || sz > max_bytes) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out_bytes.resize(static_cast<std::size_t>(sz));
    if (sz > 0) {
        in.read(reinterpret_cast<char*>(out_bytes.data()), static_cast<std::streamsize>(sz));
        if (!in || static_cast<std::uint64_t>(in.gcount()) != sz) {
            out_bytes.clear();
            return false;
        }
    }
    return true;
}

bool IsValidSafeDirectoryTree(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec) || ec) {
        return false;
    }
    for (auto cur = dir; !cur.empty(); cur = cur.parent_path()) {
        if (std::filesystem::is_symlink(cur, ec) || ec) {
            return false;
        }
        if (cur == cur.parent_path()) {
            break;
        }
    }
    return true;
}

bool ParseManifestDigestMetadata(
    const std::vector<std::uint8_t>& manifest_bytes,
    VerifiedPackDigest& out_digest,
    std::string& out_error) {
    if (manifest_bytes.empty() || manifest_bytes.size() > ModelPackVerifier::kMaxManifestBytes) {
        out_error = "manifest_size_invalid";
        return false;
    }
    if (!ModelPackVerifier::ComputeSha256(
            manifest_bytes.data(), manifest_bytes.size(), out_digest.manifest_sha256)) {
        out_error = "manifest_hash_failed";
        return false;
    }

    try {
        const auto doc = nlohmann::json::parse(manifest_bytes.begin(), manifest_bytes.end());
        if (!doc.is_object()) {
            out_error = "manifest_not_object";
            return false;
        }
        out_digest.pack_id = doc.value("pack_id", std::string{});
        out_digest.version = doc.value("version", std::string{});
        out_digest.capability = doc.value("capability", std::string{});
        out_digest.license = doc.value("license", std::string{});
        if (out_digest.pack_id.empty() || out_digest.pack_id.size() > 128 ||
            out_digest.version.empty() || out_digest.version.size() > 64 ||
            out_digest.capability.empty() || out_digest.capability.size() > 64) {
            out_error = "manifest_metadata_invalid";
            return false;
        }
        for (char ch : out_digest.pack_id) {
            const unsigned char u = static_cast<unsigned char>(ch);
            if (!(std::isalnum(u) || ch == '.' || ch == '_' || ch == '-')) {
                out_error = "manifest_pack_id_invalid";
                return false;
            }
        }

        const nlohmann::json* assets_node = nullptr;
        if (doc.contains("assets") && doc["assets"].is_array()) {
            assets_node = &doc["assets"];
        } else if (doc.contains("files") && doc["files"].is_array()) {
            assets_node = &doc["files"];
        } else {
            out_error = "manifest_assets_missing";
            return false;
        }
        if (assets_node->size() > 512) {
            out_error = "manifest_too_many_assets";
            return false;
        }

        std::unordered_set<std::string> seen_paths;
        out_digest.assets.reserve(assets_node->size());
        for (const auto& item : *assets_node) {
            if (!item.is_object()) {
                out_error = "manifest_asset_invalid";
                return false;
            }
            const std::string rel_path = item.value("path", std::string{});
            if (!ModelPackVerifier::IsSafeRelativeAssetPath(rel_path) ||
                !seen_paths.insert(rel_path).second) {
                out_error = "manifest_asset_path_invalid";
                return false;
            }
            if (!item.contains("size") || !item["size"].is_number_unsigned()) {
                out_error = "manifest_asset_size_invalid";
                return false;
            }
            const std::uint64_t byte_size = item["size"].get<std::uint64_t>();
            if (byte_size > ModelPackVerifier::kMaxAssetBytes) {
                out_error = "manifest_asset_oversize";
                return false;
            }
            const std::string sha_hex = item.value("sha256", std::string{});
            VerifiedPackAsset asset;
            asset.rel_path = rel_path;
            asset.byte_size = byte_size;
            if (!ModelPackVerifier::DecodeHexSha256(sha_hex, asset.sha256)) {
                out_error = "manifest_asset_sha256_invalid";
                return false;
            }
            out_digest.assets.push_back(std::move(asset));
        }
        return true;
    } catch (...) {
        out_error = "manifest_parse_error";
        return false;
    }
}

} // namespace

bool ModelPackVerifier::ComputeSha256(
    const std::uint8_t* data,
    std::size_t len,
    std::array<std::uint8_t, 32>& out_digest) noexcept {
    using CtxPtr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    CtxPtr ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!ctx) {
        return false;
    }
    unsigned int out_len = 0;
    const unsigned char dummy = 0;
    const unsigned char* ptr = (len == 0 || !data) ? &dummy : data;
    if (EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1 ||
        EVP_DigestUpdate(ctx.get(), ptr, len) != 1 ||
        EVP_DigestFinal_ex(ctx.get(), out_digest.data(), &out_len) != 1 ||
        out_len != 32) {
        ERR_clear_error();
        return false;
    }
    return true;
}

bool ModelPackVerifier::VerifyEd25519(
    const std::uint8_t* payload,
    std::size_t payload_len,
    const std::uint8_t* signature_64,
    std::size_t sig_len,
    const std::array<std::uint8_t, 32>& public_key) noexcept {
    if (!signature_64 || sig_len != 64) {
        return false;
    }
    using KeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using CtxPtr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    KeyPtr key(EVP_PKEY_new_raw_public_key(
                   EVP_PKEY_ED25519, nullptr, public_key.data(), public_key.size()),
               &EVP_PKEY_free);
    CtxPtr ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!key || !ctx) {
        ERR_clear_error();
        return false;
    }
    static constexpr std::uint8_t kEmpty = 0;
    const std::uint8_t* data = (payload_len == 0 || !payload) ? &kEmpty : payload;
    const bool ok =
        EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) == 1 &&
        EVP_DigestVerify(ctx.get(), signature_64, sig_len, data, payload_len) == 1;
    if (!ok) {
        ERR_clear_error();
    }
    return ok;
}

bool ModelPackVerifier::IsSafeRelativeAssetPath(std::string_view rel_path) noexcept {
    if (rel_path.empty() || rel_path.size() > 256) {
        return false;
    }
    if (rel_path.front() == '/' || rel_path.back() == '/') {
        return false;
    }
    if (rel_path.find('\\') != std::string_view::npos ||
        rel_path.find(':') != std::string_view::npos ||
        rel_path.find('\0') != std::string_view::npos) {
        return false;
    }
    std::size_t start = 0;
    while (start < rel_path.size()) {
        const std::size_t slash = rel_path.find('/', start);
        const std::size_t len = (slash == std::string_view::npos)
            ? (rel_path.size() - start)
            : (slash - start);
        const std::string_view seg = rel_path.substr(start, len);
        if (seg.empty() || seg == "." || seg == "..") {
            return false;
        }
        for (char ch : seg) {
            const unsigned char u = static_cast<unsigned char>(ch);
            if (u < 0x20 || u == 0x7F) {
                return false;
            }
        }
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    return true;
}

bool ModelPackVerifier::DecodeHexSha256(
    std::string_view hex,
    std::array<std::uint8_t, 32>& out_digest) noexcept {
    if (hex.size() != 64) {
        return false;
    }
    for (std::size_t i = 0; i < 32; ++i) {
        const int hi = HexDigit(hex[i * 2]);
        const int lo = HexDigit(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out_digest[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool ModelPackVerifier::DecodeHexPublicKey(
    std::string_view hex,
    std::array<std::uint8_t, 32>& out_pubkey) noexcept {
    return DecodeHexSha256(hex, out_pubkey);
}

PackVerifyResult ModelPackVerifier::VerifyPack(
    const std::string& pack_path,
    const std::vector<std::array<std::uint8_t, 32>>& trusted_public_keys,
    bool require_signature) {
    PackVerifyResult result;
    if (pack_path.empty()) {
        result.code = COHAVORA_PLUGIN_INVALID_ARG;
        result.error_code = "pack_path_empty";
        return result;
    }

    std::filesystem::path raw = Utf8ToPath(pack_path);
    if (HasParentTraversal(raw)) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_path_traversal";
        return result;
    }

    std::error_code ec;
    if (!std::filesystem::exists(raw, ec) || ec) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_not_found";
        return result;
    }
    if (std::filesystem::is_symlink(raw, ec) || ec) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_symlink_rejected";
        return result;
    }

    std::filesystem::path canonical = std::filesystem::weakly_canonical(raw, ec);
    if (ec || canonical.empty()) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_canonical_failed";
        return result;
    }

    const bool is_dir = std::filesystem::is_directory(canonical, ec);
    if (ec) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_stat_failed";
        return result;
    }

    std::vector<std::uint8_t> manifest_bytes;
    std::vector<std::uint8_t> sig_bytes;
    bool has_sig = false;

    if (is_dir) {
        if (!IsValidSafeDirectoryTree(canonical)) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "pack_dir_unsafe";
            return result;
        }
        result.digest.is_archive = false;
        result.digest.source_path = PathToUtf8(canonical);

        if (!ReadRegularFileBounded(canonical / "manifest.json", kMaxManifestBytes, manifest_bytes)) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "manifest_missing";
            return result;
        }
        const auto sig_path = canonical / "manifest.sig";
        if (std::filesystem::exists(sig_path, ec) && !ec) {
            has_sig = ReadRegularFileBounded(sig_path, 256, sig_bytes);
            if (!has_sig) {
                result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
                result.error_code = "signature_read_failed";
                return result;
            }
        }
        if (!ParseManifestDigestMetadata(manifest_bytes, result.digest, result.error_code)) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            return result;
        }
        // Verify Ed25519 signature BEFORE reading asset payloads.
        bool sig_ok = false;
        if (has_sig && sig_bytes.size() == 64) {
            for (const auto& pub : trusted_public_keys) {
                if (VerifyEd25519(manifest_bytes.data(), manifest_bytes.size(),
                                  sig_bytes.data(), sig_bytes.size(), pub)) {
                    sig_ok = true;
                    break;
                }
            }
        }
        // Release raw manifest bytes immediately; never retain raw manifest text.
        std::vector<std::uint8_t>{}.swap(manifest_bytes);
        std::vector<std::uint8_t>{}.swap(sig_bytes);

        if (require_signature && !sig_ok) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = has_sig ? "signature_invalid" : "signature_missing";
            return result;
        }
        result.digest.signature_verified = sig_ok;

        // Verify all asset sizes & SHA-256 digests.
        for (const auto& asset : result.digest.assets) {
            const auto asset_path = canonical / Utf8ToPath(asset.rel_path);
            std::vector<std::uint8_t> buf;
            if (!ReadRegularFileBounded(asset_path, asset.byte_size, buf) ||
                buf.size() != asset.byte_size) {
                result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
                result.error_code = "asset_size_mismatch";
                return result;
            }
            std::array<std::uint8_t, 32> actual_sha{};
            if (!ComputeSha256(buf.data(), buf.size(), actual_sha) ||
                actual_sha != asset.sha256) {
                result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
                result.error_code = "asset_sha256_mismatch";
                return result;
            }
        }
        result.code = COHAVORA_PLUGIN_OK;
        result.error_code.clear();
        return result;
    }

    // Archive (.chvpack ZIP) path
    if (!std::filesystem::is_regular_file(canonical, ec) || ec) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_not_regular_file";
        return result;
    }
    const std::uint64_t archive_size = std::filesystem::file_size(canonical, ec);
    if (ec || archive_size == 0) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_empty";
        return result;
    }

    std::ifstream zip(canonical, std::ios::binary);
    if (!zip) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_open_failed";
        return result;
    }

    std::vector<ZipEntryMeta> entries;
    if (!ParseZipCentralDirectory(zip, archive_size, entries)) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "pack_zip_corrupt";
        return result;
    }

    const ZipEntryMeta* manifest_entry = nullptr;
    const ZipEntryMeta* sig_entry = nullptr;
    for (const auto& e : entries) {
        if (!IsSafeRelativeAssetPath(e.name)) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "pack_zip_path_invalid";
            return result;
        }
        if (e.name == "manifest.json") {
            manifest_entry = &e;
        } else if (e.name == "manifest.sig") {
            sig_entry = &e;
        }
    }
    if (!manifest_entry) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "manifest_missing";
        return result;
    }
    if (!ReadZipEntryPayload(zip, archive_size, *manifest_entry, kMaxManifestBytes, manifest_bytes)) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = "manifest_read_failed";
        return result;
    }
    if (sig_entry) {
        has_sig = ReadZipEntryPayload(zip, archive_size, *sig_entry, 256, sig_bytes);
        if (!has_sig) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "signature_read_failed";
            return result;
        }
    }

    result.digest.is_archive = true;
    result.digest.source_path = PathToUtf8(canonical);
    if (!ParseManifestDigestMetadata(manifest_bytes, result.digest, result.error_code)) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        return result;
    }

    bool sig_ok = false;
    if (has_sig && sig_bytes.size() == 64) {
        for (const auto& pub : trusted_public_keys) {
            if (VerifyEd25519(manifest_bytes.data(), manifest_bytes.size(),
                              sig_bytes.data(), sig_bytes.size(), pub)) {
                sig_ok = true;
                break;
            }
        }
    }
    // Release raw manifest text immediately; cache retains only 32B SHA-256 digest.
    std::vector<std::uint8_t>{}.swap(manifest_bytes);
    std::vector<std::uint8_t>{}.swap(sig_bytes);

    if (require_signature && !sig_ok) {
        result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
        result.error_code = has_sig ? "signature_invalid" : "signature_missing";
        return result;
    }
    result.digest.signature_verified = sig_ok;

    for (auto& asset : result.digest.assets) {
        const ZipEntryMeta* found = nullptr;
        for (const auto& e : entries) {
            if (e.name == asset.rel_path) {
                found = &e;
                break;
            }
        }
        if (!found) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "asset_missing";
            return result;
        }
        std::vector<std::uint8_t> buf;
        std::uint64_t payload_offset = 0;
        if (!ReadZipEntryPayload(zip, archive_size, *found, asset.byte_size, buf, &payload_offset) ||
            buf.size() != asset.byte_size) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "asset_size_mismatch";
            return result;
        }
        std::array<std::uint8_t, 32> actual_sha{};
        if (!ComputeSha256(buf.data(), buf.size(), actual_sha) ||
            actual_sha != asset.sha256) {
            result.code = COHAVORA_PLUGIN_VERIFY_FAILED;
            result.error_code = "asset_sha256_mismatch";
            return result;
        }
        asset.local_header_offset = found->local_header_offset;
        asset.data_offset = payload_offset;
        asset.compressed_size = found->compressed_size;
        asset.compression_method = found->compression_method;
    }

    result.code = COHAVORA_PLUGIN_OK;
    result.error_code.clear();
    return result;
}

cohavora_plugin_result ModelPackVerifier::ReadVerifiedAsset(
    const VerifiedPackDigest& pack,
    std::string_view rel_path,
    std::vector<std::uint8_t>& out_bytes,
    std::string* out_error) {
    out_bytes.clear();
    if (!IsSafeRelativeAssetPath(rel_path)) {
        if (out_error) *out_error = "asset_path_invalid";
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    const VerifiedPackAsset* target = nullptr;
    for (const auto& asset : pack.assets) {
        if (asset.rel_path == rel_path) {
            target = &asset;
            break;
        }
    }
    if (!target) {
        if (out_error) *out_error = "asset_not_in_manifest";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    const std::filesystem::path src = Utf8ToPath(pack.source_path);
    std::error_code ec;
    if (std::filesystem::is_symlink(src, ec) || ec) {
        if (out_error) *out_error = "pack_symlink_rejected";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    if (!pack.is_archive) {
        const auto asset_path = src / Utf8ToPath(target->rel_path);
        if (!ReadRegularFileBounded(asset_path, target->byte_size, out_bytes) ||
            out_bytes.size() != target->byte_size) {
            out_bytes.clear();
            if (out_error) *out_error = "asset_read_failed";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
    } else {
        const std::uint64_t file_size = std::filesystem::file_size(src, ec);
        if (ec || file_size == 0) {
            if (out_error) *out_error = "pack_stat_failed";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        std::ifstream zip(src, std::ios::binary);
        if (!zip) {
            if (out_error) *out_error = "pack_open_failed";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        std::vector<ZipEntryMeta> entries;
        if (!ParseZipCentralDirectory(zip, file_size, entries)) {
            if (out_error) *out_error = "pack_zip_corrupt";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
        const ZipEntryMeta* found = nullptr;
        for (const auto& e : entries) {
            if (e.name == target->rel_path) {
                found = &e;
                break;
            }
        }
        if (!found ||
            !ReadZipEntryPayload(zip, file_size, *found, target->byte_size, out_bytes) ||
            out_bytes.size() != target->byte_size) {
            out_bytes.clear();
            if (out_error) *out_error = "asset_extract_failed";
            return COHAVORA_PLUGIN_VERIFY_FAILED;
        }
    }

    // Re-verify SHA-256 against the cached 32-byte digest to catch TOCTOU tampering.
    std::array<std::uint8_t, 32> actual_sha{};
    if (!ComputeSha256(out_bytes.data(), out_bytes.size(), actual_sha) ||
        actual_sha != target->sha256) {
        std::vector<std::uint8_t>{}.swap(out_bytes);
        if (out_error) *out_error = "asset_sha256_mismatch";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
    return COHAVORA_PLUGIN_OK;
}

bool ModelPackVerifier::CreateSignedChvpackFromSeed(
    const std::string& output_chvpack_path,
    const std::string& pack_id,
    const std::string& version,
    const std::string& capability,
    const std::vector<BaselinePackAssetInput>& assets,
    const std::array<std::uint8_t, 32>& ed25519_seed,
    std::array<std::uint8_t, 32>& out_public_key) {
    if (output_chvpack_path.empty() || pack_id.empty() || version.empty() || capability.empty()) {
        return false;
    }

    using KeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using CtxPtr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    KeyPtr priv(EVP_PKEY_new_raw_private_key(
                    EVP_PKEY_ED25519, nullptr, ed25519_seed.data(), ed25519_seed.size()),
                &EVP_PKEY_free);
    if (!priv) {
        ERR_clear_error();
        return false;
    }
    std::size_t pub_len = out_public_key.size();
    if (EVP_PKEY_get_raw_public_key(priv.get(), out_public_key.data(), &pub_len) != 1 ||
        pub_len != 32) {
        ERR_clear_error();
        return false;
    }

    nlohmann::json assets_json = nlohmann::json::array();
    for (const auto& a : assets) {
        if (!IsSafeRelativeAssetPath(a.rel_path)) {
            return false;
        }
        std::array<std::uint8_t, 32> sha{};
        if (!ComputeSha256(a.bytes.data(), a.bytes.size(), sha)) {
            return false;
        }
        assets_json.push_back({
            {"path", a.rel_path},
            {"size", static_cast<std::uint64_t>(a.bytes.size())},
            {"sha256", BytesToHex(sha.data(), sha.size())},
        });
    }

    nlohmann::json manifest = {
        {"schema", 1},
        {"pack_id", pack_id},
        {"version", version},
        {"capability", capability},
        {"license", "MIT"},
        {"assets", std::move(assets_json)},
    };
    const std::string manifest_str = manifest.dump();

    std::array<std::uint8_t, 64> sig{};
    std::size_t sig_len = sig.size();
    CtxPtr ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!ctx ||
        EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, priv.get()) != 1 ||
        EVP_DigestSign(ctx.get(), sig.data(), &sig_len,
                       reinterpret_cast<const std::uint8_t*>(manifest_str.data()),
                       manifest_str.size()) != 1 ||
        sig_len != 64) {
        ERR_clear_error();
        return false;
    }

    struct ArchiveInput {
        std::string name;
        std::vector<std::uint8_t> data;
        std::uint32_t crc = 0;
        std::uint32_t offset = 0;
    };
    std::vector<ArchiveInput> inputs;
    inputs.reserve(assets.size() + 2);
    inputs.push_back({
        "manifest.json",
        std::vector<std::uint8_t>(manifest_str.begin(), manifest_str.end()),
        0,
        0,
    });
    inputs.push_back({
        "manifest.sig",
        std::vector<std::uint8_t>(sig.begin(), sig.end()),
        0,
        0,
    });
    for (const auto& a : assets) {
        inputs.push_back({a.rel_path, a.bytes, 0, 0});
    }

    std::vector<std::uint8_t> archive;
    for (auto& item : inputs) {
        item.offset = static_cast<std::uint32_t>(archive.size());
        item.crc = static_cast<std::uint32_t>(
            crc32(0L, item.data.empty() ? nullptr : item.data.data(),
                  static_cast<uInt>(item.data.size())));
        WriteLe32(archive, 0x04034B50U);
        WriteLe16(archive, 20);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0); // STORE
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe32(archive, item.crc);
        WriteLe32(archive, static_cast<std::uint32_t>(item.data.size()));
        WriteLe32(archive, static_cast<std::uint32_t>(item.data.size()));
        WriteLe16(archive, static_cast<std::uint16_t>(item.name.size()));
        WriteLe16(archive, 0);
        archive.insert(archive.end(), item.name.begin(), item.name.end());
        archive.insert(archive.end(), item.data.begin(), item.data.end());
    }

    const std::uint32_t cd_offset = static_cast<std::uint32_t>(archive.size());
    for (const auto& item : inputs) {
        WriteLe32(archive, 0x02014B50U);
        WriteLe16(archive, 20);
        WriteLe16(archive, 20);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe32(archive, item.crc);
        WriteLe32(archive, static_cast<std::uint32_t>(item.data.size()));
        WriteLe32(archive, static_cast<std::uint32_t>(item.data.size()));
        WriteLe16(archive, static_cast<std::uint16_t>(item.name.size()));
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe16(archive, 0);
        WriteLe32(archive, 0);
        WriteLe32(archive, item.offset);
        archive.insert(archive.end(), item.name.begin(), item.name.end());
    }
    const std::uint32_t cd_size = static_cast<std::uint32_t>(archive.size()) - cd_offset;
    WriteLe32(archive, 0x06054B50U);
    WriteLe16(archive, 0);
    WriteLe16(archive, 0);
    WriteLe16(archive, static_cast<std::uint16_t>(inputs.size()));
    WriteLe16(archive, static_cast<std::uint16_t>(inputs.size()));
    WriteLe32(archive, cd_size);
    WriteLe32(archive, cd_offset);
    WriteLe16(archive, 0);

    const auto out_path = Utf8ToPath(output_chvpack_path);
    std::error_code ec;
    if (out_path.has_parent_path()) {
        std::filesystem::create_directories(out_path.parent_path(), ec);
    }
    std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(archive.data()),
              static_cast<std::streamsize>(archive.size()));
    out.flush();
    return static_cast<bool>(out);
}

} // namespace cohavora::plugin
