// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/update/hap_package_verifier.h"

#include "src/core/update/update_manifest_core.h"

#include <nlohmann/json.hpp>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pkcs7.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cohavora::update {
namespace {

using Json = nlohmann::json;

constexpr std::size_t kIoChunkBytes = 64u * 1024u;
constexpr std::size_t kMaxCentralDirBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxEocdTailBytes = 22u + 65535u;
constexpr std::uint32_t kMaxHapSigningSubBlocks = 64u;
constexpr std::uint32_t kHapSignBlobType = 0x20000000u;
constexpr std::size_t kMaxHapSignatureSubBlockBytes = 2u * 1024u * 1024u;
constexpr int kMaxHapCertChainDepth = 32;
constexpr std::string_view kHapSigMagicBlock = "<hap sign block>";
constexpr std::string_view kHapSigMagicV2 = "HAP Sig Block 42";
constexpr std::string_view kHapSigMagicV3 = "OHOS Sig Block 3";

void SetError(std::string* out_error, std::string_view msg) {
    if (out_error) {
        out_error->assign(msg.data(), msg.size());
    }
}

std::uint16_t ReadLe16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           (static_cast<std::uint16_t>(p[1]) << 8u);
}

std::uint32_t ReadLe32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

std::uint64_t ReadLe64(const std::uint8_t* p) noexcept {
    return static_cast<std::uint64_t>(ReadLe32(p)) |
           (static_cast<std::uint64_t>(ReadLe32(p + 4u)) << 32u);
}

std::string BytesToHexLower(const std::uint8_t* data, std::size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2u);
    for (std::size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4u) & 0x0Fu]);
        out.push_back(kHex[data[i] & 0x0Fu]);
    }
    return out;
}

bool HexToBytes32(std::string_view hex, std::array<std::uint8_t, 32>& out) noexcept {
    if (hex.size() != 64u) return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < 32u; ++i) {
        const int hi = nibble(hex[i * 2u]);
        const int lo = nibble(hex[i * 2u + 1u]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool IsAllZeroBytes32(const std::array<std::uint8_t, 32>& bytes) noexcept {
    std::uint8_t acc = 0u;
    for (std::uint8_t b : bytes) {
        acc |= b;
    }
    return acc == 0u;
}

struct Pkcs7Deleter {
    void operator()(PKCS7* p) const noexcept { PKCS7_free(p); }
};

struct X509StackDeleter {
    void operator()(STACK_OF(X509)* s) const noexcept { sk_X509_free(s); }
};

struct OpenSslMemDeleter {
    void operator()(unsigned char* p) const noexcept { OPENSSL_free(p); }
};

bool ExtractHapSignerLeafSha256(
    const std::vector<std::uint8_t>& pkcs7_der,
    std::array<std::uint8_t, 32>& out_sha256,
    std::string* out_error) {
    if (pkcs7_der.empty() ||
        pkcs7_der.size() > kMaxHapSignatureSubBlockBytes ||
        pkcs7_der.size() > static_cast<std::size_t>(std::numeric_limits<long>::max())) {
        SetError(out_error, "HAP PKCS#7 application signature sub-block size out of bounds");
        return false;
    }

    const unsigned char* p = pkcs7_der.data();
    std::unique_ptr<PKCS7, Pkcs7Deleter> p7(
        d2i_PKCS7(nullptr, &p, static_cast<long>(pkcs7_der.size())));
    if (!p7) {
        ERR_clear_error();
        SetError(out_error, "Invalid PKCS#7 application signature sub-block in HAP");
        return false;
    }
    if (static_cast<std::size_t>(p - pkcs7_der.data()) != pkcs7_der.size()) {
        SetError(out_error, "Trailing data after PKCS#7 application signature sub-block in HAP");
        return false;
    }
    if (!PKCS7_type_is_signed(p7.get()) || !p7->d.sign || !p7->d.sign->cert) {
        SetError(out_error, "HAP PKCS#7 signature sub-block missing signedData certificate chain");
        return false;
    }

    STACK_OF(X509)* certs = p7->d.sign->cert;
    const int cert_count = sk_X509_num(certs);
    if (cert_count <= 0 || cert_count > kMaxHapCertChainDepth) {
        SetError(out_error, "HAP PKCS#7 certificate chain count out of bounds");
        return false;
    }

    X509* leaf_cert = nullptr;
    int non_ca_count = 0;
    for (int i = 0; i < cert_count; ++i) {
        X509* cert = sk_X509_value(certs, i);
        if (!cert) {
            SetError(out_error, "Null certificate entry in HAP PKCS#7 certificate chain");
            return false;
        }
        if (X509_check_ca(cert) == 0) {
            leaf_cert = cert;
            ++non_ca_count;
        }
    }
    if (non_ca_count == 0 || !leaf_cert) {
        SetError(out_error, "HAP PKCS#7 certificate chain contains no non-CA leaf certificate");
        return false;
    }
    if (non_ca_count > 1) {
        SetError(out_error, "HAP PKCS#7 certificate chain contains multiple non-CA certificates");
        return false;
    }

    if (!p7->d.sign->signer_info || sk_PKCS7_SIGNER_INFO_num(p7->d.sign->signer_info) <= 0) {
        SetError(out_error, "HAP PKCS#7 signature sub-block contains no signer info");
        return false;
    }
    std::unique_ptr<STACK_OF(X509), X509StackDeleter> signers(
        PKCS7_get0_signers(p7.get(), nullptr, 0));
    if (!signers || sk_X509_num(signers.get()) != 1) {
        ERR_clear_error();
        SetError(out_error, "HAP PKCS#7 signer info does not resolve to a unique signer certificate");
        return false;
    }
    X509* signer_cert = sk_X509_value(signers.get(), 0);
    if (!signer_cert || X509_cmp(signer_cert, leaf_cert) != 0) {
        SetError(out_error, "HAP PKCS#7 signer certificate does not match unique non-CA leaf certificate");
        return false;
    }

    unsigned char* raw_der = nullptr;
    const int der_len = i2d_X509(leaf_cert, &raw_der);
    std::unique_ptr<unsigned char, OpenSslMemDeleter> der_guard(raw_der);
    if (der_len <= 0 || !der_guard) {
        ERR_clear_error();
        SetError(out_error, "Failed serializing HAP signer leaf certificate to DER");
        return false;
    }

    unsigned int sha_len = 0u;
    if (EVP_Digest(
            der_guard.get(),
            static_cast<std::size_t>(der_len),
            out_sha256.data(),
            &sha_len,
            EVP_sha256(),
            nullptr) != 1 ||
        sha_len != 32u) {
        ERR_clear_error();
        SetError(out_error, "Failed computing SHA-256 of HAP signer leaf certificate");
        return false;
    }
    return true;
}

bool IsSafeZipEntryName(std::string_view name) noexcept {
    if (name.empty() || name.size() > 1024u) return false;
    if (name.front() == '/' || name.front() == '\\') return false;
    std::size_t seg_start = 0;
    for (std::size_t i = 0; i <= name.size(); ++i) {
        if (i < name.size()) {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            if (c == 0u || c == '\\' || c < 0x20u) return false;
        }
        if (i == name.size() || name[i] == '/') {
            const std::string_view seg = name.substr(seg_start, i - seg_start);
            if (seg == "..") return false;
            seg_start = i + 1u;
        }
    }
    return true;
}

struct FileStamp {
    std::int64_t size = 0;
    std::int64_t mtime_ns = 0;
    bool operator==(const FileStamp& other) const noexcept {
        return size == other.size && mtime_ns == other.mtime_ns;
    }
};

class LockedReadOnlyFile final {
public:
    ~LockedReadOnlyFile() { Close(); }

    bool Open(const std::string& utf8_path, FileStamp& out_stamp) {
        Close();
#ifdef _WIN32
        const int wlen = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS,
            utf8_path.data(), static_cast<int>(utf8_path.size()), nullptr, 0);
        if (wlen <= 0) return false;
        std::wstring wpath(static_cast<std::size_t>(wlen), L'\0');
        MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS,
            utf8_path.data(), static_cast<int>(utf8_path.size()), wpath.data(), wlen);
        HANDLE h = CreateFileW(
            wpath.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
            nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(h, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            CloseHandle(h);
            return false;
        }
        handle_ = h;
        return Stat(out_stamp);
#else
        const int fd = ::open(utf8_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat st{};
        if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            ::close(fd);
            return false;
        }
        fd_ = fd;
        return Stat(out_stamp);
#endif
    }

    bool Stat(FileStamp& out_stamp) const {
#ifdef _WIN32
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle_, &info)) return false;
        ULARGE_INTEGER sz{};
        sz.LowPart = info.nFileSizeLow;
        sz.HighPart = info.nFileSizeHigh;
        ULARGE_INTEGER mt{};
        mt.LowPart = info.ftLastWriteTime.dwLowDateTime;
        mt.HighPart = info.ftLastWriteTime.dwHighDateTime;
        if (sz.QuadPart > static_cast<ULONGLONG>(std::numeric_limits<std::int64_t>::max())) {
            return false;
        }
        out_stamp.size = static_cast<std::int64_t>(sz.QuadPart);
        out_stamp.mtime_ns = static_cast<std::int64_t>(mt.QuadPart);
        return true;
#else
        if (fd_ < 0) return false;
        struct stat st{};
        if (::fstat(fd_, &st) != 0 || !S_ISREG(st.st_mode)) return false;
        out_stamp.size = static_cast<std::int64_t>(st.st_size);
#if defined(__APPLE__)
        out_stamp.mtime_ns = static_cast<std::int64_t>(st.st_mtimespec.tv_sec) * 1000000000LL +
                             static_cast<std::int64_t>(st.st_mtimespec.tv_nsec);
#else
        out_stamp.mtime_ns = static_cast<std::int64_t>(st.st_mtim.tv_sec) * 1000000000LL +
                             static_cast<std::int64_t>(st.st_mtim.tv_nsec);
#endif
        return true;
#endif
    }

    bool ReadAt(std::int64_t offset, std::uint8_t* dst, std::size_t count) const {
        if (offset < 0) return false;
        std::size_t done = 0;
#ifdef _WIN32
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER pos{};
        pos.QuadPart = offset;
        if (!SetFilePointerEx(handle_, pos, nullptr, FILE_BEGIN)) return false;
        while (done < count) {
            const DWORD want = static_cast<DWORD>(std::min<std::size_t>(count - done, 1024u * 1024u));
            DWORD got = 0;
            if (!ReadFile(handle_, dst + done, want, &got, nullptr) || got == 0) {
                return false;
            }
            done += static_cast<std::size_t>(got);
        }
        return true;
#else
        if (fd_ < 0) return false;
        while (done < count) {
            const ssize_t got = ::pread(
                fd_, dst + done, count - done, static_cast<off_t>(offset + static_cast<std::int64_t>(done)));
            if (got <= 0) return false;
            done += static_cast<std::size_t>(got);
        }
        return true;
#endif
    }

    void Close() noexcept {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }

private:
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

struct ZipEntryLoc {
    bool found = false;
    std::uint16_t method = 0;
    std::uint32_t crc32 = 0;
    std::uint32_t compressed_size = 0;
    std::uint32_t uncompressed_size = 0;
    std::uint32_t local_header_offset = 0;
};

bool ExtractBoundedZipEntry(
    const LockedReadOnlyFile& file,
    std::int64_t cd_offset,
    const ZipEntryLoc& loc,
    std::size_t max_bytes,
    std::string& out_text,
    std::string* out_error) {
    if (!loc.found) return false;
    if (loc.method != 0u && loc.method != 8u) {
        SetError(out_error, "Unsupported ZIP compression method in HAP metadata entry");
        return false;
    }
    if (loc.compressed_size > max_bytes || loc.uncompressed_size > max_bytes) {
        SetError(out_error, "HAP metadata entry exceeds decompression resource budget");
        return false;
    }
    if (static_cast<std::int64_t>(loc.local_header_offset) + 30LL > cd_offset) {
        SetError(out_error, "HAP local file header offset out of bounds");
        return false;
    }
    std::uint8_t lfh[30]{};
    if (!file.ReadAt(static_cast<std::int64_t>(loc.local_header_offset), lfh, sizeof(lfh)) ||
        ReadLe32(lfh) != 0x04034B50u) {
        SetError(out_error, "Invalid HAP local file header signature");
        return false;
    }
    const std::uint16_t lfh_name_len = ReadLe16(lfh + 26);
    const std::uint16_t lfh_extra_len = ReadLe16(lfh + 28);
    const std::int64_t data_offset = static_cast<std::int64_t>(loc.local_header_offset) + 30LL +
                                     static_cast<std::int64_t>(lfh_name_len) +
                                     static_cast<std::int64_t>(lfh_extra_len);
    if (data_offset < 0 ||
        data_offset + static_cast<std::int64_t>(loc.compressed_size) > cd_offset) {
        SetError(out_error, "HAP metadata entry data range exceeds archive boundary");
        return false;
    }

    std::vector<std::uint8_t> compressed(loc.compressed_size);
    if (loc.compressed_size > 0u &&
        !file.ReadAt(data_offset, compressed.data(), compressed.size())) {
        SetError(out_error, "Failed to read HAP metadata entry bytes");
        return false;
    }

    std::string inflated;
    if (loc.method == 0u) {
        if (loc.compressed_size != loc.uncompressed_size) {
            SetError(out_error, "Stored HAP metadata entry size mismatch");
            return false;
        }
        inflated.assign(reinterpret_cast<const char*>(compressed.data()), compressed.size());
    } else {
        z_stream strm{};
        strm.next_in = compressed.empty() ? Z_NULL : compressed.data();
        strm.avail_in = static_cast<uInt>(compressed.size());
        if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
            SetError(out_error, "Failed to initialize zlib inflater for HAP metadata");
            return false;
        }
        struct InflateGuard {
            z_stream* s;
            ~InflateGuard() { inflateEnd(s); }
        } guard{&strm};

        std::array<std::uint8_t, 16384> out_chunk{};
        int ret = Z_OK;
        while (ret != Z_STREAM_END) {
            strm.next_out = out_chunk.data();
            strm.avail_out = static_cast<uInt>(out_chunk.size());
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END) {
                SetError(out_error, "Corrupt DEFLATE stream in HAP metadata entry");
                return false;
            }
            const std::size_t produced = out_chunk.size() - static_cast<std::size_t>(strm.avail_out);
            if (produced > max_bytes - inflated.size()) {
                SetError(out_error, "HAP metadata entry exceeded decompression cap");
                return false;
            }
            inflated.append(reinterpret_cast<const char*>(out_chunk.data()), produced);
            if (ret == Z_OK && strm.avail_in == 0u && produced == 0u) {
                SetError(out_error, "Truncated DEFLATE stream in HAP metadata entry");
                return false;
            }
        }
        if (inflated.size() != loc.uncompressed_size) {
            SetError(out_error, "Inflated HAP metadata size does not match Central Directory");
            return false;
        }
    }

    const uLong actual_crc = ::crc32(
        0L,
        inflated.empty() ? Z_NULL : reinterpret_cast<const Bytef*>(inflated.data()),
        static_cast<uInt>(inflated.size()));
    if (static_cast<std::uint32_t>(actual_crc) != loc.crc32) {
        SetError(out_error, "HAP metadata entry CRC32 verification failed");
        return false;
    }
    if (!IsValidUtf8(inflated)) {
        SetError(out_error, "HAP metadata entry is not valid UTF-8");
        return false;
    }
    out_text = std::move(inflated);
    return true;
}

struct HapSigningBlockInfo {
    bool present = false;
    std::int64_t block_start = 0;
    bool has_app_signature_blob = false;
    bool duplicate_app_signature_blob = false;
    std::int64_t app_signature_offset = 0;
    std::uint32_t app_signature_length = 0;
};

// Validates the HAP Signing Block immediately preceding the ZIP Central Directory
// (at [cd_offset - block_size, cd_offset)), rejecting arbitrary magic substrings
// embedded inside regular ZIP entry payloads or archive comments.
bool VerifyHapSigningBlockAtCentralDir(
    const LockedReadOnlyFile& file,
    std::int64_t cd_offset,
    HapSigningBlockInfo& out_info,
    std::string* out_error) {
    out_info = HapSigningBlockInfo{};
    out_info.block_start = cd_offset;
    if (cd_offset < 32LL) {
        return true;
    }

    std::uint8_t footer32[32]{};
    if (!file.ReadAt(cd_offset - 32LL, footer32, sizeof(footer32))) {
        SetError(out_error, "Failed reading HAP signing block trailer before Central Directory");
        return false;
    }

    // Format A: OpenHarmony hap-sign-tool 32-byte SigningBlockHeader
    // [uint32 blockCount][uint64 blockSize][char magic[16]][uint32 version]
    const std::string_view magic32(reinterpret_cast<const char*>(footer32 + 12u), 16u);
    if (magic32 == kHapSigMagicBlock || magic32 == kHapSigMagicV2 || magic32 == kHapSigMagicV3) {
        const std::uint32_t block_count = ReadLe32(footer32);
        const std::uint64_t block_size = ReadLe64(footer32 + 4u);
        const std::uint32_t version = ReadLe32(footer32 + 28u);
        const std::uint64_t min_block_size = 32ULL + static_cast<std::uint64_t>(block_count) * 12ULL;
        if (block_count == 0u || block_count > kMaxHapSigningSubBlocks ||
            (magic32 == kHapSigMagicBlock && version < 3u) ||
            block_size < min_block_size ||
            block_size > static_cast<std::uint64_t>(cd_offset)) {
            SetError(out_error, "Malformed OHOS/HAP signing block header geometry before Central Directory");
            return false;
        }
        const std::int64_t block_start = cd_offset - static_cast<std::int64_t>(block_size);
        const std::size_t dir_bytes = static_cast<std::size_t>(block_count) * 12u;
        std::vector<std::uint8_t> sub_dir(dir_bytes);
        if (!file.ReadAt(block_start, sub_dir.data(), dir_bytes)) {
            SetError(out_error, "Failed reading OHOS/HAP signing sub-block directory");
            return false;
        }
        const std::uint64_t payload_limit = block_size - 32ULL;
        for (std::uint32_t i = 0; i < block_count; ++i) {
            const std::uint8_t* entry = sub_dir.data() + static_cast<std::size_t>(i) * 12u;
            const std::uint32_t sub_type = ReadLe32(entry);
            const std::uint32_t sub_len = ReadLe32(entry + 4u);
            const std::uint32_t sub_off = ReadLe32(entry + 8u);
            if (sub_off < dir_bytes ||
                static_cast<std::uint64_t>(sub_off) + static_cast<std::uint64_t>(sub_len) > payload_limit) {
                SetError(out_error, "Corrupt OHOS/HAP signing sub-block offset or length");
                return false;
            }
            if (sub_type == kHapSignBlobType) {
                if (out_info.has_app_signature_blob) {
                    out_info.duplicate_app_signature_blob = true;
                } else {
                    out_info.has_app_signature_blob = true;
                    out_info.app_signature_offset = block_start + static_cast<std::int64_t>(sub_off);
                    out_info.app_signature_length = sub_len;
                }
            }
        }
        out_info.present = true;
        out_info.block_start = block_start;
        return true;
    }

    // Format B: Legacy V2 24-byte APK-style signing block trailer immediately before cd_offset
    // [uint64 size_of_block_head][pairs...][uint64 size_of_block_tail][char magic[16]]
    const std::uint8_t* footer24 = footer32 + 8u;
    const std::string_view magic24(reinterpret_cast<const char*>(footer24 + 8u), 16u);
    if (magic24 == kHapSigMagicV2 || magic24 == kHapSigMagicV3) {
        const std::uint64_t size_of_block = ReadLe64(footer24);
        if (size_of_block < 24ULL ||
            size_of_block > static_cast<std::uint64_t>(cd_offset) - 8ULL) {
            SetError(out_error, "Invalid V2 HAP signing block size before Central Directory");
            return false;
        }
        const std::int64_t block_start = cd_offset - static_cast<std::int64_t>(size_of_block + 8ULL);
        std::uint8_t head8[8]{};
        if (!file.ReadAt(block_start, head8, sizeof(head8)) ||
            ReadLe64(head8) != size_of_block) {
            SetError(out_error, "Mismatched V2 HAP signing block leading size prefix");
            return false;
        }
        std::int64_t pair_pos = block_start + 8LL;
        const std::int64_t pairs_end = cd_offset - 24LL;
        std::uint32_t pair_count = 0u;
        while (pair_pos < pairs_end) {
            if (pair_count >= kMaxHapSigningSubBlocks || pairs_end - pair_pos < 12LL) {
                SetError(out_error, "Malformed V2 HAP signing block pair table");
                return false;
            }
            std::uint8_t pair_hdr[12]{};
            if (!file.ReadAt(pair_pos, pair_hdr, sizeof(pair_hdr))) {
                SetError(out_error, "Failed reading V2 HAP signing block pair header");
                return false;
            }
            const std::uint64_t pair_len = ReadLe64(pair_hdr);
            const std::uint32_t pair_id = ReadLe32(pair_hdr + 8u);
            if (pair_len < 4ULL ||
                pair_len > static_cast<std::uint64_t>(pairs_end - pair_pos - 8LL)) {
                SetError(out_error, "Corrupt V2 HAP signing block pair length");
                return false;
            }
            const std::uint64_t value_len = pair_len - 4ULL;
            const std::int64_t value_offset = pair_pos + 12LL;
            if (pair_id == kHapSignBlobType) {
                if (value_len > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
                    SetError(out_error, "V2 HAP application signature sub-block exceeds size budget");
                    return false;
                }
                if (out_info.has_app_signature_blob) {
                    out_info.duplicate_app_signature_blob = true;
                } else {
                    out_info.has_app_signature_blob = true;
                    out_info.app_signature_offset = value_offset;
                    out_info.app_signature_length = static_cast<std::uint32_t>(value_len);
                }
            }
            pair_pos += 8LL + static_cast<std::int64_t>(pair_len);
            ++pair_count;
        }
        out_info.present = true;
        out_info.block_start = block_start;
        return true;
    }

    return true;
}

} // namespace

bool VerifyHapPackageFile(
    const std::string& file_path,
    const HapVerifyPolicy& policy,
    HapVerifiedMetadata* out_meta,
    std::string* out_error) {
    if (file_path.empty()) {
        SetError(out_error, "Empty HAP file path");
        return false;
    }
    std::array<std::uint8_t, 32> expected_sha256{};
    if (!HexToBytes32(policy.expected_sha256_hex, expected_sha256)) {
        SetError(out_error, "Expected HAP SHA-256 must be 64 hexadecimal characters");
        return false;
    }
    const bool check_signer = !policy.expected_signer_sha256_hex.empty();
    std::array<std::uint8_t, 32> expected_signer_sha256{};
    if (check_signer) {
        if (!HexToBytes32(policy.expected_signer_sha256_hex, expected_signer_sha256) ||
            IsAllZeroBytes32(expected_signer_sha256)) {
            SetError(out_error, "Expected HAP signer SHA-256 must be 64 non-zero hexadecimal characters");
            return false;
        }
    }
    if (policy.expected_size < 0 || policy.expected_size > kMaxPackageBytes) {
        SetError(out_error, "Expected HAP size out of range");
        return false;
    }
    if (policy.max_zip_entries == 0u || policy.max_metadata_entry_bytes == 0u) {
        SetError(out_error, "Invalid HAP decompression budget");
        return false;
    }

    LockedReadOnlyFile file;
    FileStamp before{};
    if (!file.Open(file_path, before)) {
        SetError(out_error, "Unable to open HAP package as a regular non-symlink file");
        return false;
    }
    if (before.size <= 0 || before.size > kMaxPackageBytes) {
        SetError(out_error, "HAP package size out of bounds");
        return false;
    }
    if (policy.expected_size > 0 && before.size != policy.expected_size) {
        SetError(out_error, "HAP package byte size does not match signed manifest");
        return false;
    }

    // Single streaming pass for full-archive SHA-256 verification.
    using MdCtx = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    MdCtx md_ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!md_ctx || EVP_DigestInit_ex(md_ctx.get(), EVP_sha256(), nullptr) != 1) {
        SetError(out_error, "Failed to initialize SHA-256 verifier");
        return false;
    }

    std::vector<std::uint8_t> chunk(kIoChunkBytes);
    std::int64_t pos = 0;
    while (pos < before.size) {
        const std::size_t want = static_cast<std::size_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(kIoChunkBytes), before.size - pos));
        if (!file.ReadAt(pos, chunk.data(), want)) {
            SetError(out_error, "Failed while reading HAP package for digest verification");
            return false;
        }
        if (EVP_DigestUpdate(md_ctx.get(), chunk.data(), want) != 1) {
            SetError(out_error, "Failed updating SHA-256 digest");
            return false;
        }
        pos += static_cast<std::int64_t>(want);
    }

    std::array<std::uint8_t, 32> actual_sha256{};
    unsigned int digest_len = 0;
    if (EVP_DigestFinal_ex(md_ctx.get(), actual_sha256.data(), &digest_len) != 1 || digest_len != 32u) {
        SetError(out_error, "Failed finalizing SHA-256 digest");
        return false;
    }
    if (CRYPTO_memcmp(actual_sha256.data(), expected_sha256.data(), 32u) != 0) {
        SetError(out_error, "HAP package SHA-256 verification failed");
        return false;
    }

    // Locate ZIP End of Central Directory (EOCD) without decompressing archive.
    if (before.size < 22LL) {
        SetError(out_error, "HAP archive is too small to be a valid ZIP container");
        return false;
    }
    const std::size_t tail_len = static_cast<std::size_t>(
        std::min<std::int64_t>(before.size, static_cast<std::int64_t>(kMaxEocdTailBytes)));
    const std::int64_t tail_start = before.size - static_cast<std::int64_t>(tail_len);
    std::vector<std::uint8_t> tail(tail_len);
    if (!file.ReadAt(tail_start, tail.data(), tail_len)) {
        SetError(out_error, "Failed reading HAP ZIP trailer");
        return false;
    }

    std::size_t eocd_rel = std::string::npos;
    for (std::size_t off = tail_len - 22u; ; --off) {
        if (ReadLe32(tail.data() + off) == 0x06054B50u) {
            const std::uint16_t comment_len = ReadLe16(tail.data() + off + 20u);
            if (off + 22u + comment_len == tail_len) {
                eocd_rel = off;
                break;
            }
        }
        if (off == 0u) break;
    }
    if (eocd_rel == std::string::npos) {
        SetError(out_error, "HAP archive is missing a valid ZIP End of Central Directory");
        return false;
    }
    const std::uint8_t* eocd = tail.data() + eocd_rel;
    const std::uint16_t disk_num = ReadLe16(eocd + 4u);
    const std::uint16_t cd_disk = ReadLe16(eocd + 6u);
    const std::uint16_t entries_on_disk = ReadLe16(eocd + 8u);
    const std::uint16_t total_entries = ReadLe16(eocd + 10u);
    const std::uint32_t cd_size = ReadLe32(eocd + 12u);
    const std::uint32_t cd_offset = ReadLe32(eocd + 16u);
    const std::int64_t eocd_abs_offset = tail_start + static_cast<std::int64_t>(eocd_rel);

    if (disk_num != 0u || cd_disk != 0u || entries_on_disk != total_entries ||
        total_entries == 0xFFFFu || cd_size == 0xFFFFFFFFu || cd_offset == 0xFFFFFFFFu) {
        SetError(out_error, "Unsupported multi-disk or ZIP64 overflow structure in HAP");
        return false;
    }
    if (total_entries > policy.max_zip_entries) {
        SetError(out_error, "HAP archive entry count exceeds safety budget");
        return false;
    }
    if (cd_size == 0u || cd_size > kMaxCentralDirBytes ||
        static_cast<std::int64_t>(cd_offset) + static_cast<std::int64_t>(cd_size) > eocd_abs_offset) {
        SetError(out_error, "HAP ZIP Central Directory bounds invalid");
        return false;
    }

    HapSigningBlockInfo sig_info{};
    if (!VerifyHapSigningBlockAtCentralDir(
            file, static_cast<std::int64_t>(cd_offset), sig_info, out_error)) {
        return false;
    }
    const bool has_signing_block = sig_info.present;
    const std::int64_t signing_block_start = sig_info.block_start;
    if ((policy.require_signing_block || check_signer) && !has_signing_block) {
        SetError(out_error, "HAP package is missing a valid OHOS/HAP signing block");
        return false;
    }
    std::string actual_signer_sha256_hex;
    if (check_signer) {
        if (sig_info.duplicate_app_signature_blob) {
            SetError(out_error, "HAP signing block contains duplicate application signature sub-blocks");
            return false;
        }
        if (!sig_info.has_app_signature_blob || sig_info.app_signature_length == 0u) {
            SetError(out_error, "HAP signing block is missing application PKCS#7 signature sub-block");
            return false;
        }
        if (sig_info.app_signature_length > kMaxHapSignatureSubBlockBytes) {
            SetError(out_error, "HAP application signature sub-block exceeds size budget");
            return false;
        }
        std::vector<std::uint8_t> pkcs7_bytes(sig_info.app_signature_length);
        if (!file.ReadAt(sig_info.app_signature_offset, pkcs7_bytes.data(), pkcs7_bytes.size())) {
            SetError(out_error, "Failed reading HAP application PKCS#7 signature sub-block");
            return false;
        }
        std::array<std::uint8_t, 32> actual_signer_sha256{};
        const bool extracted = ExtractHapSignerLeafSha256(pkcs7_bytes, actual_signer_sha256, out_error);
        std::vector<std::uint8_t>().swap(pkcs7_bytes);
        if (!extracted) {
            return false;
        }
        if (CRYPTO_memcmp(actual_signer_sha256.data(), expected_signer_sha256.data(), 32u) != 0) {
            SetError(out_error, "HAP signer certificate SHA-256 does not match signed manifest");
            return false;
        }
        actual_signer_sha256_hex = BytesToHexLower(actual_signer_sha256.data(), actual_signer_sha256.size());
    }
    const std::int64_t zip_data_end_offset = has_signing_block
        ? signing_block_start
        : static_cast<std::int64_t>(cd_offset);

    std::vector<std::uint8_t> cd(cd_size);
    if (!file.ReadAt(static_cast<std::int64_t>(cd_offset), cd.data(), cd_size)) {
        SetError(out_error, "Failed reading HAP ZIP Central Directory");
        return false;
    }

    ZipEntryLoc pack_info_loc;
    ZipEntryLoc module_json_loc;
    std::uint64_t total_uncompressed = 0u;
    std::uint32_t parsed_entries = 0u;
    bool has_expected_abi_so = policy.expected_abi.empty();
    const std::string abi_prefix = policy.expected_abi.empty()
        ? std::string()
        : ("libs/" + policy.expected_abi + "/");

    std::size_t cd_pos = 0u;
    while (cd_pos < cd.size()) {
        if (cd_pos + 46u > cd.size() || ReadLe32(cd.data() + cd_pos) != 0x02014B50u) {
            SetError(out_error, "Malformed ZIP Central Directory entry in HAP");
            return false;
        }
        ++parsed_entries;
        if (parsed_entries > policy.max_zip_entries) {
            SetError(out_error, "HAP archive entry count exceeds safety budget");
            return false;
        }
        const std::uint16_t method = ReadLe16(cd.data() + cd_pos + 10u);
        const std::uint32_t entry_crc = ReadLe32(cd.data() + cd_pos + 16u);
        const std::uint32_t comp_size = ReadLe32(cd.data() + cd_pos + 20u);
        const std::uint32_t uncomp_size = ReadLe32(cd.data() + cd_pos + 24u);
        const std::uint16_t name_len = ReadLe16(cd.data() + cd_pos + 28u);
        const std::uint16_t extra_len = ReadLe16(cd.data() + cd_pos + 30u);
        const std::uint16_t comment_len = ReadLe16(cd.data() + cd_pos + 32u);
        const std::uint32_t lfh_offset = ReadLe32(cd.data() + cd_pos + 42u);

        if (comp_size == 0xFFFFFFFFu || uncomp_size == 0xFFFFFFFFu || lfh_offset == 0xFFFFFFFFu) {
            SetError(out_error, "ZIP64 overflow sentinel rejected in HAP entry");
            return false;
        }
        if (static_cast<std::int64_t>(lfh_offset) + 30LL +
            static_cast<std::int64_t>(name_len) +
            static_cast<std::int64_t>(comp_size) > zip_data_end_offset) {
            SetError(out_error, "HAP ZIP entry overlaps signing block or Central Directory");
            return false;
        }
        if (static_cast<std::uint64_t>(uncomp_size) >
            policy.max_total_uncompressed_bytes - total_uncompressed) {
            SetError(out_error, "HAP archive total uncompressed size exceeds safety budget");
            return false;
        }
        total_uncompressed += static_cast<std::uint64_t>(uncomp_size);

        const std::size_t next_pos = cd_pos + 46u + name_len + extra_len + comment_len;
        if (next_pos > cd.size()) {
            SetError(out_error, "Truncated ZIP Central Directory entry in HAP");
            return false;
        }
        const std::string_view entry_name(
            reinterpret_cast<const char*>(cd.data() + cd_pos + 46u), name_len);
        if (!IsSafeZipEntryName(entry_name)) {
            SetError(out_error, "Unsafe or path-traversal ZIP entry name in HAP");
            return false;
        }
        if (!abi_prefix.empty() &&
            entry_name.size() > abi_prefix.size() + 3u &&
            entry_name.compare(0, abi_prefix.size(), abi_prefix) == 0 &&
            entry_name.compare(entry_name.size() - 3u, 3u, ".so") == 0) {
            has_expected_abi_so = true;
        }
        if (entry_name == "pack.info") {
            if (pack_info_loc.found) {
                SetError(out_error, "Duplicate pack.info entry in HAP");
                return false;
            }
            pack_info_loc = ZipEntryLoc{true, method, entry_crc, comp_size, uncomp_size, lfh_offset};
        } else if (entry_name == "module.json") {
            if (module_json_loc.found) {
                SetError(out_error, "Duplicate module.json entry in HAP");
                return false;
            }
            module_json_loc = ZipEntryLoc{true, method, entry_crc, comp_size, uncomp_size, lfh_offset};
        }
        cd_pos = next_pos;
    }
    if (parsed_entries != total_entries) {
        SetError(out_error, "HAP ZIP Central Directory entry count mismatch");
        return false;
    }
    if (!has_expected_abi_so) {
        SetError(out_error, "HAP archive is missing native libraries for the expected ABI");
        return false;
    }

    std::string pkg_bundle_name;
    std::int64_t pkg_version_code = 0;
    std::string pkg_version_name;

    if (pack_info_loc.found) {
        std::string pack_text;
        if (!ExtractBoundedZipEntry(
                file, zip_data_end_offset, pack_info_loc,
                policy.max_metadata_entry_bytes, pack_text, out_error)) {
            return false;
        }
        const Json parsed = Json::parse(pack_text, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            SetError(out_error, "Malformed pack.info JSON in HAP");
            return false;
        }
        if (parsed.contains("summary") && parsed.at("summary").is_object() &&
            parsed.at("summary").contains("app") && parsed.at("summary").at("app").is_object()) {
            const Json& app = parsed.at("summary").at("app");
            if (app.contains("bundleName") && app.at("bundleName").is_string()) {
                pkg_bundle_name = app.at("bundleName").get<std::string>();
            }
            if (app.contains("version") && app.at("version").is_object()) {
                const Json& ver = app.at("version");
                if (ver.contains("code") && ver.at("code").is_number_integer()) {
                    pkg_version_code = ver.at("code").get<std::int64_t>();
                }
                if (ver.contains("name") && ver.at("name").is_string()) {
                    pkg_version_name = ver.at("name").get<std::string>();
                }
            }
        }
    }

    if ((pkg_bundle_name.empty() || pkg_version_code <= 0 || pkg_version_name.empty()) &&
        module_json_loc.found) {
        std::string mod_text;
        if (!ExtractBoundedZipEntry(
                file, zip_data_end_offset, module_json_loc,
                policy.max_metadata_entry_bytes, mod_text, out_error)) {
            return false;
        }
        const Json parsed = Json::parse(mod_text, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            SetError(out_error, "Malformed module.json in HAP");
            return false;
        }
        if (parsed.contains("app") && parsed.at("app").is_object()) {
            const Json& app = parsed.at("app");
            if (pkg_bundle_name.empty() && app.contains("bundleName") && app.at("bundleName").is_string()) {
                pkg_bundle_name = app.at("bundleName").get<std::string>();
            }
            if (pkg_version_code <= 0 && app.contains("versionCode") && app.at("versionCode").is_number_integer()) {
                pkg_version_code = app.at("versionCode").get<std::int64_t>();
            }
            if (pkg_version_name.empty() && app.contains("versionName") && app.at("versionName").is_string()) {
                pkg_version_name = app.at("versionName").get<std::string>();
            }
        }
    }

    if (pkg_bundle_name.empty() || pkg_version_code <= 0) {
        SetError(out_error, "HAP archive is missing bundleName or versionCode metadata");
        return false;
    }
    if (!policy.expected_bundle_name.empty() && pkg_bundle_name != policy.expected_bundle_name) {
        SetError(out_error, "HAP bundleName does not match expected application identity");
        return false;
    }
    if (policy.expected_version_code > 0 && pkg_version_code != policy.expected_version_code) {
        SetError(out_error, "HAP versionCode does not match signed manifest");
        return false;
    }
    if (policy.min_installed_version_code > 0 && pkg_version_code <= policy.min_installed_version_code) {
        SetError(out_error, "HAP version downgrade blocked");
        return false;
    }
    if (!policy.expected_version_name.empty() && !pkg_version_name.empty() &&
        pkg_version_name != policy.expected_version_name) {
        SetError(out_error, "HAP versionName does not match signed manifest");
        return false;
    }

    FileStamp after{};
    if (!file.Stat(after) || !(before == after)) {
        SetError(out_error, "HAP file changed during verification");
        return false;
    }

    if (out_meta) {
        out_meta->bundle_name = pkg_bundle_name;
        out_meta->version_code = pkg_version_code;
        out_meta->version_name = pkg_version_name;
        out_meta->file_size = before.size;
        out_meta->sha256_hex = BytesToHexLower(actual_sha256.data(), actual_sha256.size());
        out_meta->signer_sha256_hex = actual_signer_sha256_hex;
        out_meta->has_signing_block = has_signing_block;
        out_meta->zip_entry_count = parsed_entries;
        out_meta->total_uncompressed_bytes = total_uncompressed;
    }
    return true;
}

} // namespace cohavora::update
