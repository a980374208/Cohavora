// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry_checkpoint.h"

#include <nlohmann/json.hpp>
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <mutex>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace livekit::telemetry {
namespace {

#if !defined(_WIN32)
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

struct ActiveProcessTelemetryRuns {
    std::mutex mutex;
    std::vector<std::pair<std::filesystem::path, std::string>> entries;
};

ActiveProcessTelemetryRuns& ProcessTelemetryRuns() {
    static ActiveProcessTelemetryRuns state;
    return state;
}

std::filesystem::path NormalizeTelemetryLockRoot(const std::filesystem::path& root) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(root, ec);
    if (!ec && !canonical.empty()) {
        return canonical;
    }
    ec.clear();
    return std::filesystem::absolute(root, ec).lexically_normal();
}
#endif

using Json = nlohmann::json;
constexpr std::string_view kDirectoryPrefix = "cohavora-telemetry-v2-";
constexpr std::size_t kMaximumManifestBytes = kTelemetryCheckpointMaximumManifestBytes;
constexpr std::size_t kMaximumSegmentBytes = 4 * 1024 * 1024;
constexpr std::size_t kMaximumSegments = 4096;

thread_local TelemetryCheckpointWork* active_work = nullptr;

std::optional<std::uint64_t> CurrentThreadCpu100ns() noexcept {
#if defined(_WIN32)
    FILETIME birth{}, exit{}, kernel{}, user{};
    if (GetThreadTimes(GetCurrentThread(), &birth, &exit, &kernel, &user)) {
        const auto ticks = [](FILETIME value) {
            return (static_cast<std::uint64_t>(value.dwHighDateTime) << 32) |
                value.dwLowDateTime;
        };
        return ticks(kernel) + ticks(user);
    }
#endif
    return std::nullopt;
}

class CheckpointWorkScope final {
public:
    CheckpointWorkScope(TelemetryCheckpointWork* requested, bool append)
        : previous_(active_work) {
        if (!active_work) active_work = requested;
        if (!active_work) return;
        if (append) ++active_work->append_calls;
        else ++active_work->inspect_calls;
        if (!previous_) {
            ++active_work->operations;
            began_ = std::chrono::steady_clock::now();
            cpu_began_ = CurrentThreadCpu100ns();
        }
    }
    ~CheckpointWorkScope() {
        if (active_work && !previous_) {
            const auto cpu_end = CurrentThreadCpu100ns();
            const auto elapsed = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - began_).count());
            active_work->operation_wall_ns += elapsed;
            active_work->operation_max_wall_ns = (std::max)(
                active_work->operation_max_wall_ns, elapsed);
            if (cpu_began_ && cpu_end && *cpu_end >= *cpu_began_)
                active_work->thread_cpu_100ns += *cpu_end - *cpu_began_;
            else ++active_work->thread_cpu_failures;
        }
        active_work = previous_;
    }
    CheckpointWorkScope(const CheckpointWorkScope&) = delete;
    CheckpointWorkScope& operator=(const CheckpointWorkScope&) = delete;
private:
    TelemetryCheckpointWork* previous_;
    std::chrono::steady_clock::time_point began_{};
    std::optional<std::uint64_t> cpu_began_;
};

using Sha256Digest = std::array<std::uint8_t, SHA256_DIGEST_LENGTH>;
static_assert(SHA256_DIGEST_LENGTH == 32);

struct Validated final {
    Sha256Digest sha256{};
    std::uint64_t first_revision = 0;
    std::uint64_t last_revision = 0;
    std::uint64_t generation = 0;

    bool operator==(const Validated& other) const noexcept {
        return first_revision == other.first_revision &&
            last_revision == other.last_revision &&
            generation == other.generation &&
            sha256 == other.sha256;
    }
};

std::size_t HashValidated(const Validated& key) noexcept {
    std::uint64_t digest_low = 0;
    std::memcpy(&digest_low, key.sha256.data(), sizeof(digest_low));
    std::uint64_t h = digest_low ^ (key.first_revision * 0x9e3779b97f4a7c15ULL);
    h ^= (key.last_revision + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2));
    h ^= (key.generation + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2));
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31;
    return static_cast<std::size_t>(h);
}

    static std::optional<Sha256Digest> DecodeHexSha256(std::string_view hex) noexcept {
        if (hex.size() != SHA256_DIGEST_LENGTH * 2) return std::nullopt;
        const auto nibble = [](char ch) noexcept -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            return -1;
        };
        Sha256Digest digest{};
        for (std::size_t i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
            const int hi = nibble(hex[i * 2]);
            const int lo = nibble(hex[i * 2 + 1]);
            if (hi < 0 || lo < 0) return std::nullopt;
            digest[i] = static_cast<std::uint8_t>((hi << 4) | lo);
        }
        return digest;
    }

class ValidationCache final {
public:
    explicit ValidationCache(std::size_t capacity) : capacity_(capacity) {}
    ValidationCache(const ValidationCache&) = delete;
    ValidationCache& operator=(const ValidationCache&) = delete;
    bool Contains(const Validated& key) noexcept {
        if (live_count_ == 0 || buckets_.empty()) return false;
        const std::size_t pos = FindBucketPos(key);
        const std::uint32_t idx = buckets_[pos];
        if (idx == kInvalid) return false;
        MoveToFront(idx);
        return true;
    }
    void Remember(Validated key) {
        if (capacity_ == 0) return;
        if (Contains(key)) return;
        if (live_count_ == capacity_) {
            const std::uint32_t evict = tail_;
            const std::size_t old_pos = FindBucketPos(nodes_[evict].value);
            EraseBucketSlot(old_pos);
            nodes_[evict].value = std::move(key);
            MoveToFront(evict);
            buckets_[FindBucketPos(nodes_[evict].value)] = evict;
            return;
        }
        if (nodes_.capacity() == 0) {
            nodes_.reserve(std::min<std::size_t>(capacity_, 16));
        }
        EnsureBucketsFor(live_count_ + 1);
        std::uint32_t idx = kInvalid;
        if (free_head_ != kInvalid) {
            idx = free_head_;
            free_head_ = nodes_[idx].next;
            nodes_[idx] = Node{std::move(key), kInvalid, head_};
        } else {
            idx = static_cast<std::uint32_t>(nodes_.size());
            nodes_.push_back(Node{std::move(key), kInvalid, head_});
        }
        if (head_ != kInvalid) nodes_[head_].prev = idx;
        head_ = idx;
        if (tail_ == kInvalid) tail_ = idx;
        buckets_[FindBucketPos(nodes_[idx].value)] = idx;
        ++live_count_;
    }
    void Forget(const Validated& key) noexcept {
        if (live_count_ == 0 || buckets_.empty()) return;
        const std::size_t pos = FindBucketPos(key);
        const std::uint32_t idx = buckets_[pos];
        if (idx == kInvalid) return;
        EraseBucketSlot(pos);
        const std::uint32_t p = nodes_[idx].prev;
        const std::uint32_t n = nodes_[idx].next;
        if (p != kInvalid) nodes_[p].next = n;
        else head_ = n;
        if (n != kInvalid) nodes_[n].prev = p;
        else tail_ = p;
        nodes_[idx].value = {};
        nodes_[idx].prev = kInvalid;
        nodes_[idx].next = free_head_;
        free_head_ = idx;
        --live_count_;
    }
private:
    static constexpr std::uint32_t kInvalid = (std::numeric_limits<std::uint32_t>::max)();
    struct Node final {
        Validated value;
        std::uint32_t prev = kInvalid;
        std::uint32_t next = kInvalid;
    };

    std::size_t FindBucketPos(const Validated& key) const noexcept {
        const std::size_t mask = buckets_.size() - 1;
        std::size_t pos = HashValidated(key) & mask;
        while (buckets_[pos] != kInvalid && !(nodes_[buckets_[pos]].value == key)) {
            pos = (pos + 1) & mask;
        }
        return pos;
    }

    void EraseBucketSlot(std::size_t pos) noexcept {
        const std::size_t mask = buckets_.size() - 1;
        std::size_t empty = pos;
        std::size_t curr = (empty + 1) & mask;
        while (buckets_[curr] != kInvalid) {
            const std::size_t home = HashValidated(nodes_[buckets_[curr]].value) & mask;
            if (((curr - home) & mask) >= ((curr - empty) & mask)) {
                buckets_[empty] = buckets_[curr];
                empty = curr;
            }
            curr = (curr + 1) & mask;
        }
        buckets_[empty] = kInvalid;
    }

    void MoveToFront(std::uint32_t idx) noexcept {
        if (idx == head_) return;
        const std::uint32_t p = nodes_[idx].prev;
        const std::uint32_t n = nodes_[idx].next;
        if (p != kInvalid) nodes_[p].next = n;
        if (n != kInvalid) nodes_[n].prev = p;
        if (tail_ == idx) tail_ = p;
        nodes_[idx].prev = kInvalid;
        nodes_[idx].next = head_;
        if (head_ != kInvalid) nodes_[head_].prev = idx;
        head_ = idx;
        if (tail_ == kInvalid) tail_ = idx;
    }

    void EnsureBucketsFor(std::size_t needed) {
        if (!buckets_.empty() && needed * 2 <= buckets_.size()) return;
        std::size_t next_size = buckets_.empty() ? 16 : buckets_.size();
        while (next_size < needed * 2) next_size *= 2;
        buckets_.assign(next_size, kInvalid);
        for (std::uint32_t i = head_; i != kInvalid; i = nodes_[i].next) {
            buckets_[FindBucketPos(nodes_[i].value)] = i;
        }
    }

    const std::size_t capacity_;
    std::vector<Node> nodes_;
    std::vector<std::uint32_t> buckets_;
    std::uint32_t head_ = kInvalid;
    std::uint32_t tail_ = kInvalid;
    std::uint32_t free_head_ = kInvalid;
    std::size_t live_count_ = 0;
};

// Record proofs are short-lived and produced for every revision. Sharing
// their LRU with immutable segment proofs evicts completed history every few
// seconds, forcing a full JSON reparse on the persistence worker at the next
// maintenance scan. Keep the two bounded working sets independent.
ValidationCache& ValidatedRecords() {
    static thread_local ValidationCache cache{256};
    return cache;
}

ValidationCache& ValidatedSegments() {
    // A sequential inspection must retain an entire supported report. A
    // smaller LRU evicts the next proof before it can be reused on every scan.
    // Entries contain only hashes and bounds; disk reads and SHA-256 remain
    // mandatory even on a cache hit. Record proofs keep their smaller budget.
    static thread_local ValidationCache cache{kMaximumSegments};
    return cache;
}

// A checkpoint row only needs two integer fields for boundary validation.
// SAX still validates every byte (syntax, escapes and UTF-8), without building
// hundreds of metric object maps per snapshot on the persistence worker.
class CheckpointRowValidator final : public nlohmann::json_sax<Json> {
public:
    bool null() override { return Scalar(); }
    bool boolean(bool) override { return Scalar(); }
    bool number_integer(number_integer_t value) override {
        return value >= 0 ? Number(static_cast<std::uint64_t>(value)) : Scalar();
    }
    bool number_unsigned(number_unsigned_t value) override { return Number(value); }
    bool number_float(number_float_t, const string_t&) override { return Scalar(); }
    bool string(string_t&) override { return Scalar(); }
    bool binary(binary_t&) override { return Scalar(); }
    bool start_object(std::size_t) override {
        if (depth_ == 0) object_ = true;
        Scalar();
        ++depth_;
        return true;
    }
    bool end_object() override { --depth_; return true; }
    bool start_array(std::size_t) override { Scalar(); ++depth_; return true; }
    bool end_array() override { --depth_; return true; }
    bool key(string_t& value) override {
        if (depth_ == 1) {
            field_ = value == "revision" ? 1 : value == "session_generation" ? 2 : 0;
            if (field_ == 1) revision_valid_ = false;
            if (field_ == 2) generation_valid_ = false;
        }
        return true;
    }
    bool parse_error(std::size_t, const std::string&,
                     const nlohmann::detail::exception&) override { return false; }
    bool Valid(std::uint64_t first, std::uint64_t last, std::uint64_t generation) const {
        return object_ && revision_valid_ && generation_valid_ &&
            revision_ >= first && revision_ <= last && generation_ == generation;
    }
private:
    bool Scalar() {
        if (depth_ == 1) {
            if (field_ == 1) revision_valid_ = false;
            if (field_ == 2) generation_valid_ = false;
        }
        return true;
    }
    bool Number(std::uint64_t value) {
        if (depth_ == 1) {
            if (field_ == 1) { revision_ = value; revision_valid_ = true; }
            if (field_ == 2) { generation_ = value; generation_valid_ = true; }
        }
        return true;
    }
    unsigned depth_ = 0;
    unsigned field_ = 0;
    bool object_ = false;
    bool revision_valid_ = false;
    bool generation_valid_ = false;
    std::uint64_t revision_ = 0;
    std::uint64_t generation_ = 0;
};

bool IsOpaqueId(std::string_view value) noexcept {
    if (value.size() != 32) return false;
    return std::all_of(value.begin(), value.end(), [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

std::string SegmentName(std::uint64_t revision) {
    std::ostringstream output;
    output << "segment-" << std::setw(20) << std::setfill('0') << revision
           << ".jsonl";
    return output.str();
}

bool IsSegmentFile(std::string_view name) noexcept {
    if (name.size() != 34 || !name.starts_with("segment-") ||
        !name.ends_with(".jsonl")) return false;
    return std::all_of(name.begin() + 8, name.begin() + 28,
        [](char ch) { return ch >= '0' && ch <= '9'; });
}

bool IsOwnedFile(std::string_view name) noexcept {
    if (name == "manifest.json" || name == "manifest.json.tmp" ||
        name == "writer.lock" || IsSegmentFile(name)) return true;
    return name.size() > 4 && name.ends_with(".tmp") &&
        IsSegmentFile(name.substr(0, name.size() - 4));
}

bool IsLegacyOwnedFile(std::string_view name) noexcept {
    return name == "manifest.json" || name == "session.json" ||
        name == "metrics.jsonl" || name == "metrics.csv" ||
        name == "manifest.json.tmp" || name == "session.json.tmp" ||
        name == "metrics.jsonl.tmp" || name == "metrics.csv.tmp";
}

std::uint64_t SaturatingAdd(std::uint64_t left,
                            std::uint64_t right) noexcept {
    return right > (std::numeric_limits<std::uint64_t>::max)() - left
        ? (std::numeric_limits<std::uint64_t>::max)() : left + right;
}

std::optional<std::uint64_t> OwnedBytes(const std::filesystem::path& root) {
    std::error_code error;
    if (std::filesystem::is_symlink(root, error) || error ||
        !std::filesystem::is_directory(root, error) || error) return std::nullopt;
    std::uint64_t total = 0;
    std::size_t directories = 0;
    for (std::filesystem::directory_iterator it(root, error), end;
         !error && it != end; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (name == "losses-v1.json" || name == "losses-v1.json.tmp") {
            if (it->is_symlink(error) || error ||
                !it->is_regular_file(error) || error) return std::nullopt;
            total = SaturatingAdd(total, it->file_size(error));
            if (error) return std::nullopt;
            continue;
        }
        const bool v2 = name.starts_with("cohavora-telemetry-v2-");
        const bool v1 = IsRetiredTelemetryDirectory(name) ||
            (name.starts_with(".cohavora-telemetry-tmp-") && IsOpaqueId(std::string_view(name).substr(24)));
        if (!v1 && !v2) continue;
        if (it->is_symlink(error) || error || !it->is_directory(error) || error ||
            ++directories > 4096) return std::nullopt;
        for (std::filesystem::directory_iterator files(it->path(), error);
             !error && files != end; files.increment(error)) {
            const auto file = files->path().filename().string();
            if (!(v2 ? IsOwnedFile(file) : IsLegacyOwnedFile(file))) continue;
            if (files->is_symlink(error) || error ||
                !files->is_regular_file(error) || error) return std::nullopt;
            const auto size = files->file_size(error);
            if (error || size > (std::numeric_limits<std::uint64_t>::max)() - total)
                return std::nullopt;
            total += size;
        }
        if (error) return std::nullopt;
    }
    return error ? std::nullopt : std::optional<std::uint64_t>(total);
}

Sha256Digest Sha256RawUnaccounted(std::string_view content) {
    Sha256Digest digest{};
    SHA256(reinterpret_cast<const unsigned char*>(content.data()),
           content.size(), digest.data());
    return digest;
}

Sha256Digest Sha256Raw(std::string_view content) {
    Sha256Digest digest{};
    const auto began = active_work ? std::chrono::steady_clock::now()
                                   : std::chrono::steady_clock::time_point{};
    SHA256(reinterpret_cast<const unsigned char*>(content.data()),
           content.size(), digest.data());
    if (active_work) {
        ++active_work->hash_calls;
        active_work->hash_bytes += content.size();
        active_work->hash_wall_ns += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - began).count());
    }
    return digest;
}

std::string HexEncodeSha256(const Sha256Digest& digest) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(digest.size() * 2);
    for (const auto byte : digest) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

std::string Sha256(std::string_view content) {
    return HexEncodeSha256(Sha256Raw(content));
}

bool ReadBounded(const std::filesystem::path& path, std::size_t maximum,
                 std::string& content) {
    if (active_work) ++active_work->read_calls;
    std::error_code error;
    if (std::filesystem::is_symlink(path, error) || error ||
        !std::filesystem::is_regular_file(path, error) || error) return false;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > maximum) return false;
#if defined(_WIN32)
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    struct Close { HANDLE h; ~Close() { CloseHandle(h); } } close{h};
    LARGE_INTEGER actual{};
    if (!GetFileSizeEx(h, &actual) || actual.QuadPart < 0 ||
        static_cast<std::uint64_t>(actual.QuadPart) > maximum) return false;
    content.resize(static_cast<std::size_t>(actual.QuadPart));
    std::size_t offset = 0;
    while (offset < content.size()) {
        DWORD got = 0;
        const bool ok = ReadFile(h, content.data() + offset,
            static_cast<DWORD>(content.size()-offset), &got, nullptr) != 0;
        if (active_work) active_work->read_bytes += got;
        if (!ok || !got) return false;
        offset += got;
    }
    char extra; DWORD got = 0;
    const bool ok = ReadFile(h, &extra, 1, &got, nullptr) != 0;
    if (active_work) active_work->read_bytes += got;
    return ok && got == 0;
#else
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    content.resize(static_cast<std::size_t>(size));
    input.read(content.data(), static_cast<std::streamsize>(size));
    if (active_work && input.gcount() > 0)
        active_work->read_bytes += static_cast<std::uint64_t>(input.gcount());
    return input.gcount() == static_cast<std::streamsize>(size) &&
        !input.bad() && input.peek() == std::char_traits<char>::eof();
#endif
}

#if defined(_WIN32)
bool TryPosixRename(const std::filesystem::path& temporary,
                    const std::filesystem::path& final,
                    DWORD& failure) {
    std::error_code error;
    const auto resolved = std::filesystem::absolute(final, error);
    const std::wstring target = (error ? final : resolved).wstring();
    if (target.empty() ||
        target.size() > (std::numeric_limits<DWORD>::max)() / sizeof(wchar_t)) {
        failure = ERROR_INVALID_PARAMETER;
        return false;
    }
    const HANDLE source = CreateFileW(
        temporary.c_str(),
        DELETE | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (source == INVALID_HANDLE_VALUE) {
        failure = GetLastError();
        return false;
    }
    struct Close {
        HANDLE h;
        ~Close() { CloseHandle(h); }
    } close{source};
    const auto name_bytes = static_cast<DWORD>(target.size() * sizeof(wchar_t));
    std::vector<unsigned char> buffer(
        offsetof(FILE_RENAME_INFO, FileName) + name_bytes + sizeof(wchar_t), 0);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->Flags =
        FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    info->RootDirectory = nullptr;
    info->FileNameLength = name_bytes;
    std::memcpy(info->FileName, target.data(), name_bytes);
    if (SetFileInformationByHandle(
            source, FileRenameInfoEx, info, static_cast<DWORD>(buffer.size()))) {
        return true;
    }
    failure = GetLastError();
    if (failure == ERROR_INVALID_FUNCTION || failure == ERROR_NOT_SUPPORTED ||
        failure == ERROR_INVALID_PARAMETER) {
        if (MoveFileExW(temporary.c_str(), final.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        failure = GetLastError();
    }
    return false;
}

bool PosixRemoveFile(const std::filesystem::path& path,
                     std::error_code& error) {
    error.clear();
    DWORD failure = 0;
    bool fallback = false;
    {
        const HANDLE handle = CreateFileW(
            path.c_str(),
            DELETE | SYNCHRONIZE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            failure = GetLastError();
            if (failure == ERROR_FILE_NOT_FOUND ||
                failure == ERROR_PATH_NOT_FOUND) {
                return true;
            }
            fallback = true;
        } else {
            struct Close {
                HANDLE h;
                ~Close() { CloseHandle(h); }
            } close{handle};
            FILE_DISPOSITION_INFO_EX disposition{};
            disposition.Flags = FILE_DISPOSITION_FLAG_DELETE |
                FILE_DISPOSITION_FLAG_POSIX_SEMANTICS;
            if (SetFileInformationByHandle(handle, FileDispositionInfoEx,
                                           &disposition, sizeof(disposition))) {
                return true;
            }
            failure = GetLastError();
            if (failure == ERROR_INVALID_FUNCTION ||
                failure == ERROR_NOT_SUPPORTED ||
                failure == ERROR_INVALID_PARAMETER) {
                fallback = true;
            }
        }
    }
    if (fallback) {
        return std::filesystem::remove(path, error);
    }
    error = std::error_code(static_cast<int>(failure), std::system_category());
    return false;
}
#endif

bool CommitManifest(const std::filesystem::path& temporary,
                    const std::filesystem::path& final,
                    const TelemetryCheckpointControl* control = nullptr) {
#if defined(_WIN32)
    // Readers with FILE_SHARE_DELETE survive POSIX-semantics replacement without
    // blocking; retry unshared reader/antivirus locks up to a bounded window.
    const auto deadline = std::chrono::steady_clock::now() +
        std::chrono::milliseconds(1500);
    for (;;) {
        if (control && control->Stopped()) return false;
        DWORD failure = 0;
        if (TryPosixRename(temporary, final, failure)) return true;
        if ((failure != ERROR_SHARING_VIOLATION &&
             failure != ERROR_LOCK_VIOLATION &&
             failure != ERROR_ACCESS_DENIED) ||
            std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        Sleep(10);
    }
#else
    std::error_code error;
    std::filesystem::rename(temporary, final, error);
    return !error;
#endif
}

bool WriteText(const std::filesystem::path& path, std::string_view content) {
#if defined(_WIN32)
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    struct Close { HANDLE h; ~Close() { CloseHandle(h); } } close{h};
    std::size_t offset = 0;
    while (offset < content.size()) {
        DWORD written = 0;
        if (!WriteFile(h, content.data() + offset, static_cast<DWORD>(content.size()-offset), &written, nullptr) || !written) return false;
        offset += written;
    }
    return true; // Same OS-cache guarantee as ostream::flush, not power-loss durability.
#else
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
    output.flush();
    return static_cast<bool>(output);
#endif
}

TelemetryCheckpointStatus Invalid(std::string reason,
    std::optional<TelemetryCheckpointFailure> failure = std::nullopt) {
    TelemetryCheckpointStatus result;
    result.reason = std::move(reason);
    result.failure = std::move(failure);
    return result;
}

class WriterLease final {
public:
    explicit WriterLease(const std::filesystem::path& directory,
                         const std::filesystem::path& name = L"writer.lock") {
#if defined(_WIN32)
        handle_ = CreateFileW((directory / name).c_str(),
                              GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
#else
        (void)directory;
        (void)name;
#endif
    }
    ~WriterLease() { Release(); }
    void Release() noexcept {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#endif
    }
    bool acquired() const noexcept {
#if defined(_WIN32)
        return handle_ != INVALID_HANDLE_VALUE;
#else
        return true;
#endif
    }
private:
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#endif
};

} // namespace

bool IsRetiredTelemetryDirectory(std::string_view name) noexcept {
    constexpr std::string_view prefix = "cohavora-telemetry-v1-";
    if (!name.starts_with(prefix)) return false;
    name.remove_prefix(prefix.size());
    const auto dash = name.find('-');
    return dash > 0 && dash <= 19 && IsOpaqueId(name.substr(dash + 1)) &&
        std::all_of(name.begin(), name.begin() + dash, [](char c) { return c >= '0' && c <= '9'; });
}

TelemetryCheckpointReadLease::TelemetryCheckpointReadLease(
    const std::filesystem::path& directory) {
    std::error_code error;
    if (std::filesystem::is_symlink(directory, error) || error ||
        !std::filesystem::is_directory(directory, error) || error) return;
#if defined(_WIN32)
    const auto handle = CreateFileW((directory / L"writer.lock").c_str(),
        GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    handle_ = handle;
#else
    (void)directory;
#endif
    acquired_ = true;
}

TelemetryCheckpointReadLease::~TelemetryCheckpointReadLease() {
#if defined(_WIN32)
    if (handle_) CloseHandle(static_cast<HANDLE>(handle_));
#endif
}

bool TelemetryCheckpointReadLease::acquired() const noexcept {
    return acquired_;
}

TelemetryRunLease::TelemetryRunLease(
    const std::filesystem::path& root, std::string_view run_id) {
    if (!IsOpaqueId(run_id)) return;
    std::error_code error;
    const bool exists = std::filesystem::exists(root, error);
    if (error || (exists && std::filesystem::is_symlink(root, error)) || error)
        return;
    std::filesystem::create_directories(root, error);
    if (error) return;
    path_ = root / ("run-" + std::string(run_id) + ".lock");
#if defined(_WIN32)
    const auto handle = CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    handle_ = handle;
#else
    if (std::filesystem::is_symlink(path_, error) || error) return;
    const int fd = ::open(
        path_.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return;
    }
    fd_ = fd;
    run_id_ = std::string(run_id);
    norm_root_ = NormalizeTelemetryLockRoot(root);
    {
        auto& active = ProcessTelemetryRuns();
        std::lock_guard<std::mutex> lock(active.mutex);
        active.entries.emplace_back(norm_root_, run_id_);
    }
#endif
    acquired_ = true;
}

TelemetryRunLease::~TelemetryRunLease() {
    if (!acquired_) return;
#if defined(_WIN32)
    if (handle_) CloseHandle(static_cast<HANDLE>(handle_));
    std::error_code error;
    std::filesystem::remove(path_, error);
#else
    std::error_code error;
    std::filesystem::remove(path_, error);
    {
        auto& active = ProcessTelemetryRuns();
        std::lock_guard<std::mutex> lock(active.mutex);
        auto it = std::find_if(
            active.entries.begin(),
            active.entries.end(),
            [&](const auto& item) {
                return item.second == run_id_ && item.first == norm_root_;
            });
        if (it != active.entries.end()) {
            active.entries.erase(it);
        }
    }
    if (fd_ >= 0) {
        (void)::flock(fd_, LOCK_UN);
        ::close(fd_);
        fd_ = -1;
    }
#endif
}

bool TelemetryRunLease::acquired() const noexcept { return acquired_; }

bool IsTelemetryRunActive(const std::filesystem::path& root,
                          std::string_view run_id) {
    if (!IsOpaqueId(run_id)) return true;
#if !defined(_WIN32)
    {
        const auto norm_root = NormalizeTelemetryLockRoot(root);
        auto& active = ProcessTelemetryRuns();
        std::lock_guard<std::mutex> lock(active.mutex);
        for (const auto& entry : active.entries) {
            if (entry.second == run_id && entry.first == norm_root) {
                return true;
            }
        }
    }
#endif
    const auto path = root / ("run-" + std::string(run_id) + ".lock");
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) return true;
    if (!exists) return false;
    if (std::filesystem::is_symlink(path, error) || error) return true;
#if defined(_WIN32)
    const auto handle = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return true;
    CloseHandle(handle);
    return false;
#else
    const int probe_fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (probe_fd < 0) {
        return errno != ENOENT;
    }
    if (::flock(probe_fd, LOCK_EX | LOCK_NB) != 0) {
        const int err = errno;
        ::close(probe_fd);
        if (err == EWOULDBLOCK || err == EAGAIN) {
            return true;
        }
        return true;
    }
    (void)::flock(probe_fd, LOCK_UN);
    ::close(probe_fd);
    return false;
#endif
}

TelemetryCheckpointRecord MakeTelemetryCheckpointRecord(
    const SafeTelemetryRecord& record, bool include_pipeline) {
    TelemetryCheckpointRecord result{
        .generation = record.snapshot.session_generation,
        .revision = record.snapshot.revision,
        .source_utc_ms = record.source_utc_ms,
        .complete = record.complete,
        .jsonl = SerializeSafeTelemetryCheckpointRecord(record, include_pipeline),
    };
    // This typed serializer constructs every row with these exact integer
    // bounds and validates string encoding. A caller changing either the bytes
    // or metadata loses this proof; no public API can mark raw JSON trusted.
    ValidatedRecords().Remember({Sha256Raw(result.jsonl), result.revision,
                                 result.revision, result.generation});
    return result;
}

TelemetryCheckpointStatus InspectTelemetryCheckpoint(
    const std::filesystem::path& directory, TelemetryCheckpointWork* work) {
    const CheckpointWorkScope observation{work, false};
    try {
        std::error_code error;
        if (std::filesystem::is_symlink(directory, error) || error ||
            !std::filesystem::is_directory(directory, error) || error)
            return Invalid("checkpoint_directory_invalid");
        const auto name = directory.filename().string();
        if (!name.starts_with(kDirectoryPrefix) ||
            !IsOpaqueId(std::string_view(name).substr(kDirectoryPrefix.size())))
            return Invalid("invalid_directory_id");
        std::string content;
        if (!ReadBounded(directory / "manifest.json", kMaximumManifestBytes, content))
            return Invalid("manifest_missing_or_oversized");
        const auto manifest = Json::parse(content);
        if (manifest.is_object() &&
            manifest.value("schema", std::string{}) ==
                "cohavora-telemetry-checkpoint" &&
            manifest.value("schema_version", 0u) > 2u)
            return Invalid("unsupported_version");
        if (!manifest.is_object() ||
            manifest.value("schema", std::string{}) != "cohavora-telemetry-checkpoint" ||
            manifest.value("schema_version", 0u) != 2u ||
            manifest.value("anonymous_session_id", std::string{}) !=
                name.substr(kDirectoryPrefix.size()) ||
            !manifest.contains("segments") || !manifest["segments"].is_array() ||
            manifest["segments"].size() > kMaximumSegments)
            return Invalid("manifest_incompatible");
        TelemetryCheckpointStatus result;
        result.anonymous_session_id = manifest.at("anonymous_session_id").get<std::string>();
        result.process_run_id = manifest.value("process_run_id", std::string{});
        if (!result.process_run_id.empty() &&
            !IsOpaqueId(result.process_run_id))
            return Invalid("run_id_invalid");
        result.session_generation = manifest.at("session_generation").get<std::uint64_t>();
        result.created_utc_ms = manifest.at("created_utc_ms").get<std::int64_t>();
        result.record_count = manifest.value("record_count", std::uint64_t{0});
        result.pruned_records = manifest.value("pruned_records", std::uint64_t{0});
        result.pruned_segments = manifest.value("pruned_segments", std::uint64_t{0});
        result.pruned_through_utc_ms =
            manifest.value("pruned_through_utc_ms", std::int64_t{0});
        result.missing_revisions =
            manifest.value("missing_revisions", std::uint64_t{0});
        result.missing_ranges_omitted =
            manifest.value("missing_ranges_omitted", std::uint64_t{0});
        if (manifest.contains("missing_ranges") &&
            (!manifest["missing_ranges"].is_array() ||
             manifest["missing_ranges"].size() > 128))
            return Invalid("missing_ranges_invalid");
        result.last_committed_revision = manifest.at("last_committed_revision").get<std::uint64_t>();
        result.session_complete = manifest.value("session_complete", false);
        std::uint64_t previous_revision = 0;
        std::set<std::string> names;
        for (const auto& segment : manifest["segments"]) {
            const auto file = segment.at("file").get<std::string>();
            const auto first = segment.at("first_revision").get<std::uint64_t>();
            const auto last = segment.at("last_revision").get<std::uint64_t>();
            const auto expected_size = segment.at("size_bytes").get<std::uint64_t>();
            const auto expected_hash = segment.at("sha256").get<std::string>();
            if (first <= previous_revision || last < first ||
                file != SegmentName(last) || !names.insert(file).second ||
                expected_size == 0 || expected_size > kMaximumSegmentBytes ||
                expected_hash.size() != SHA256_DIGEST_LENGTH * 2 ||
                !std::all_of(expected_hash.begin(), expected_hash.end(), [](char ch) {
                    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
                }))
                return Invalid("segment_index_invalid");
            std::string payload;
            const auto invalid_segment = [&](std::string actual_hash = {}) {
                TelemetryCheckpointFailure failure;
                failure.segment_file = file;
                failure.expected_sha256 = expected_hash;
                failure.actual_sha256 = std::move(actual_hash);
                failure.segment_first_revision = first;
                failure.segment_last_revision = last;
                return Invalid("segment_missing_or_corrupt", std::move(failure));
            };
            if (!ReadBounded(directory / file, kMaximumSegmentBytes, payload))
                return invalid_segment();
            const auto actual_digest = Sha256Raw(payload);
            const auto actual_hash = HexEncodeSha256(actual_digest);
            if (payload.size() != expected_size || payload.empty() ||
                payload.back() != '\n' || actual_hash != expected_hash) {
                return invalid_segment(actual_hash);
            }
            // Always reread and SHA-256 verify the bytes above. Only reuse the
            // expensive JSON validation for the same verified content AND
            // index constraints. File names, mtimes and sizes are not trust
            // signals. This bounded per-reader cache retains no metric data.
            const Validated validation{actual_digest, first, last, result.session_generation};
            if (!ValidatedSegments().Contains(validation)) {
                std::istringstream lines(payload);
                std::string line;
                while (std::getline(lines, line)) {
                    if (line.empty()) return Invalid("segment_line_invalid");
                    CheckpointRowValidator row;
                    if (!Json::sax_parse(line, &row))
                        return Invalid("checkpoint_parse_failed");
                    if (!row.Valid(first, last, result.session_generation))
                        return Invalid("segment_line_invalid");
                }
                ValidatedSegments().Remember(validation);
            }
            previous_revision = last;
            if (result.segment_count == 0)
                result.first_retained_source_utc_ms =
                    segment.value("first_source_utc_ms", std::int64_t{0});
            result.last_retained_source_utc_ms =
                segment.value("last_source_utc_ms", std::int64_t{0});
            result.size_bytes += expected_size;
            ++result.segment_count;
        }
        if (previous_revision != result.last_committed_revision ||
            (result.segment_count == 0 && result.last_committed_revision != 0))
            return Invalid("revision_watermark_invalid");
        result.size_bytes = 0;
        for (std::filesystem::directory_iterator it(directory, error), end;
             !error && it != end; it.increment(error)) {
            const auto file = it->path().filename().string();
            if (!IsOwnedFile(file)) continue;
            if (it->is_symlink(error) || error ||
                !it->is_regular_file(error) || error)
                return Invalid("owned_file_invalid");
            const auto size = it->file_size(error);
            if (error) return Invalid("owned_file_unreadable");
            result.size_bytes += size;
            if (file == "manifest.json.tmp" ||
                (file != "manifest.json" && file != "writer.lock" &&
                 !names.contains(file))) {
                ++result.orphan_files;
                result.orphan_bytes += size;
            }
        }
        if (error) return Invalid("checkpoint_scan_failed");
        result.valid = true;
        result.reason = result.session_complete ? "complete" : "checkpoint";
        return result;
    } catch (...) {
        return Invalid("checkpoint_parse_failed");
    }
}

namespace {

bool TryVerifyTelemetryCheckpointFromStateImpl(
    const std::filesystem::path& directory,
    const TelemetryCheckpointVerifiedState& state,
    std::string* manifest_out) {
    if (!state.status.valid || state.manifest_size == 0 ||
        state.status.orphan_files != 0 || state.status.failure.has_value()) {
        return false;
    }
    std::error_code error;
    if (std::filesystem::is_symlink(directory, error) || error ||
        !std::filesystem::is_directory(directory, error) || error) {
        return false;
    }
    const auto name = directory.filename().string();
    if (!name.starts_with(kDirectoryPrefix) ||
        std::string_view(name).substr(kDirectoryPrefix.size()) !=
            state.anonymous_session_id) {
        return false;
    }
    const auto manifest_path = directory / "manifest.json";
    if (std::filesystem::is_symlink(manifest_path, error) || error ||
        !std::filesystem::is_regular_file(manifest_path, error) || error) {
        return false;
    }
    std::string content;
    if (!ReadBounded(manifest_path, kMaximumManifestBytes, content) ||
        content.size() != state.manifest_size ||
        Sha256RawUnaccounted(content) != state.manifest_sha256) {
        return false;
    }
    std::size_t matched_segments = 0;
    std::uint64_t total_bytes = content.size();
    bool saw_manifest = false;
    std::vector<bool> seen(state.segments.size(), false);
    for (std::filesystem::directory_iterator it(directory, error), end;
         !error && it != end; it.increment(error)) {
        const auto file = it->path().filename().string();
        if (!IsOwnedFile(file)) continue;
        if (it->is_symlink(error) || error ||
            !it->is_regular_file(error) || error) {
            return false;
        }
        const auto size = it->file_size(error);
        if (error) return false;
        if (file == "manifest.json") {
            if (size != content.size()) return false;
            saw_manifest = true;
            continue;
        }
        if (file == "writer.lock") {
            if (size != 0) return false;
            continue;
        }
        bool matched = false;
        for (std::size_t i = 0; i < state.segments.size(); ++i) {
            if (!seen[i] && state.segments[i].file == file) {
                if (size != state.segments[i].size_bytes) return false;
                seen[i] = true;
                ++matched_segments;
                total_bytes += size;
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }
    if (error || !saw_manifest || matched_segments != state.segments.size() ||
        total_bytes != state.status.size_bytes) {
        return false;
    }
    if (manifest_out) *manifest_out = std::move(content);
    return true;
}

TelemetryCheckpointStatus BuildStatusFromCommittedManifest(
    const std::filesystem::path& directory,
    const Json& manifest,
    std::size_t manifest_size) {
    TelemetryCheckpointStatus status;
    status.valid = true;
    status.session_complete = manifest.value("session_complete", false);
    status.reason = status.session_complete ? "complete" : "checkpoint";
    status.anonymous_session_id =
        manifest.at("anonymous_session_id").get<std::string>();
    status.process_run_id =
        manifest.value("process_run_id", std::string{});
    status.session_generation =
        manifest.at("session_generation").get<std::uint64_t>();
    status.last_committed_revision =
        manifest.at("last_committed_revision").get<std::uint64_t>();
    const auto& segments = manifest.at("segments");
    status.segment_count = segments.size();
    status.record_count =
        manifest.value("record_count", std::uint64_t{0});
    status.created_utc_ms =
        manifest.at("created_utc_ms").get<std::int64_t>();
    status.pruned_records =
        manifest.value("pruned_records", std::uint64_t{0});
    status.pruned_segments =
        manifest.value("pruned_segments", std::uint64_t{0});
    status.pruned_through_utc_ms =
        manifest.value("pruned_through_utc_ms", std::int64_t{0});
    status.missing_revisions =
        manifest.value("missing_revisions", std::uint64_t{0});
    status.missing_ranges_omitted =
        manifest.value("missing_ranges_omitted", std::uint64_t{0});
    status.first_retained_source_utc_ms = segments.empty()
        ? 0 : segments.front().value("first_source_utc_ms", std::int64_t{0});
    status.last_retained_source_utc_ms = segments.empty()
        ? 0 : segments.back().value("last_source_utc_ms", std::int64_t{0});
    std::uint64_t total_bytes = manifest_size;
    for (const auto& segment : segments) {
        total_bytes += segment.at("size_bytes").get<std::uint64_t>();
    }
    std::error_code error;
    const auto lock_path = directory / "writer.lock";
    if (std::filesystem::is_regular_file(lock_path, error) && !error) {
        const auto lock_size = std::filesystem::file_size(lock_path, error);
        if (!error) total_bytes += lock_size;
    }
    status.size_bytes = total_bytes;
    return status;
}

void PopulateVerifiedStateFromManifest(
    std::string_view manifest_bytes,
    const Json& manifest,
    const TelemetryCheckpointStatus& status,
    TelemetryCheckpointVerifiedState* out) {
    if (!out) return;
    *out = {};
    if (!status.valid || status.orphan_files != 0 || status.failure.has_value()) {
        return;
    }
    const auto& segments = manifest.at("segments");
    out->anonymous_session_id = status.anonymous_session_id;
    out->process_run_id = status.process_run_id;
    out->manifest_sha256 = Sha256RawUnaccounted(manifest_bytes);
    out->manifest_size = manifest_bytes.size();
    out->segments.reserve(segments.size());
    for (const auto& segment : segments) {
        out->segments.push_back({
            segment.at("file").get<std::string>(),
            segment.at("size_bytes").get<std::uint64_t>(),
        });
    }
    out->status = status;
}

TelemetryCheckpointResult AppendTelemetryCheckpointCore(
    const std::filesystem::path& root,
    std::string_view anonymous_session_id,
    const std::vector<TelemetryCheckpointRecord>& records,
    std::uint64_t maximum_report_bytes,
    std::string_view process_run_id,
    std::uint64_t maximum_history_bytes,
    const TelemetryCheckpointControl* control, TelemetryCheckpointWork* work,
    TelemetryCheckpointVerifiedState* verified_state) {
    const CheckpointWorkScope observation{work, true};
    TelemetryCheckpointResult result;
    const auto stopped = [&] {
        if (!control || !control->Stopped()) return false;
        result.reason = result.manifest_replaced ? "commit_outcome_unknown" : "checkpoint_abandoned";
        return true;
    };
    if (stopped()) return result;
    result.reason = "no_records";
    if (records.empty()) return result;
    const auto& final = records.back();
    const std::string id(anonymous_session_id);
    if (!IsOpaqueId(id)) {
        result.reason = "invalid_session_id";
        return result;
    }
    if (!process_run_id.empty() && !IsOpaqueId(process_run_id)) {
        result.reason = "invalid_run_id";
        return result;
    }
    if (!std::all_of(records.begin(), records.end(), [&](const auto& item) {
            return item.generation == final.generation &&
                item.revision != 0 && !item.jsonl.empty() &&
                item.jsonl.back() == '\n' &&
                item.jsonl.size() <= kMaximumSegmentBytes;
        })) {
        result.reason = "incompatible_record_set";
        return result;
    }
    try {
        const auto directory = root / (std::string(kDirectoryPrefix) + id);
        result.report_directory = directory;
        std::error_code error;
        const bool root_exists = std::filesystem::exists(root, error);
        if (error || (root_exists && std::filesystem::is_symlink(root, error)) ||
            error) {
            result.reason = "root_link_rejected";
            return result;
        }
        error.clear();
        const bool directory_exists = std::filesystem::exists(directory, error);
        if (error || (directory_exists &&
            std::filesystem::is_symlink(directory, error)) || error) {
            result.reason = "directory_link_rejected";
            return result;
        }
        error.clear();
        std::filesystem::create_directories(root, error);
        if (error) {
            result.reason = "directory_unavailable";
            return result;
        }
        WriterLease root_lease(root, L"store.lock");
        if (!root_lease.acquired()) {
            result.reason = "store_busy";
            return result;
        }
        if (stopped()) return result;
        std::filesystem::create_directories(directory, error);
        if (error) {
            result.reason = "directory_unavailable";
            return result;
        }
        WriterLease lease(directory);
        if (!lease.acquired()) {
            result.reason = "writer_busy";
            return result;
        }
        if (stopped()) return result;
        const auto manifest_path = directory / "manifest.json";
        const bool manifest_existed = std::filesystem::exists(manifest_path);
        Json manifest;
        TelemetryCheckpointStatus pre_status;
        if (manifest_existed) {
            std::string content;
            if (verified_state != nullptr &&
                TryVerifyTelemetryCheckpointFromStateImpl(
                    directory, *verified_state, &content)) {
                pre_status = verified_state->status;
            } else {
                const auto inspected = InspectTelemetryCheckpoint(directory);
                if (!inspected.valid || inspected.session_generation !=
                        final.generation) {
                    result.status = inspected;
                    result.reason = inspected.valid ? "session_generation_mismatch" : inspected.reason;
                    return result;
                }
                if (!inspected.process_run_id.empty() &&
                    inspected.process_run_id != process_run_id) {
                    result.reason = "process_run_mismatch";
                    return result;
                }
                if (!ReadBounded(manifest_path, kMaximumManifestBytes, content)) {
                    result.reason = "manifest_unreadable";
                    return result;
                }
                pre_status = inspected;
            }
            if (!pre_status.valid || pre_status.session_generation !=
                    final.generation) {
                result.status = pre_status;
                result.reason = pre_status.valid ? "session_generation_mismatch" : pre_status.reason;
                return result;
            }
            if (!pre_status.process_run_id.empty() &&
                pre_status.process_run_id != process_run_id) {
                result.reason = "process_run_mismatch";
                return result;
            }
            manifest = Json::parse(content);
        } else {
            manifest = {
                {"schema", "cohavora-telemetry-checkpoint"},
                {"schema_version", 2},
                {"definition_version", kTelemetryDefinitionVersion},
                {"anonymous_session_id", id},
                {"process_run_id", std::string(process_run_id)},
                {"session_generation", final.generation},
                {"created_utc_ms", final.source_utc_ms},
                {"record_count", 0},
                {"pruned_records", 0},
                {"pruned_segments", 0},
                {"pruned_through_utc_ms", 0},
                {"missing_revisions", 0},
                {"missing_ranges_omitted", 0},
                {"missing_ranges", Json::array()},
                {"last_committed_revision", 0},
                {"session_complete", false},
                {"segments", Json::array()},
            };
        }
        if (stopped()) return result;
        const auto watermark = manifest.at("last_committed_revision").get<std::uint64_t>();
        if (manifest.value("session_complete", false) &&
            final.revision > watermark) {
            result.reason = "session_already_complete";
            return result;
        }
        std::string payload;
        std::uint64_t first_revision = 0;
        std::uint64_t last_revision = watermark;
        std::int64_t previous_source = 0;
        if (!manifest["segments"].empty())
            previous_source = manifest["segments"].back().value(
                "last_source_utc_ms", std::int64_t{0});
        std::int64_t first_source = 0;
        std::int64_t last_source = 0;
        std::uint64_t added_records = 0;
        bool generated_records = true;
        std::vector<std::string> obsolete_segments;
        std::vector<Validated> obsolete_validations;
        std::filesystem::path segment_path;
        std::filesystem::path segment_temp;
        for (const auto& record : records) {
            if (record.revision <= watermark) continue;
            if (record.revision <= last_revision) {
                result.reason = "revision_order_invalid";
                return result;
            }
            if (record.revision - last_revision > 1) {
                const auto missing = record.revision - last_revision - 1;
                manifest["missing_revisions"] =
                    manifest.value("missing_revisions", std::uint64_t{0}) + missing;
                if (!manifest.contains("missing_ranges"))
                    manifest["missing_ranges"] = Json::array();
                if (manifest["missing_ranges"].size() < 128) {
                    manifest["missing_ranges"].push_back({
                        {"first_revision", last_revision + 1},
                        {"last_revision", record.revision - 1},
                        {"after_source_utc_ms", previous_source},
                        {"before_source_utc_ms", record.source_utc_ms},
                    });
                } else {
                    manifest["missing_ranges_omitted"] =
                        manifest.value("missing_ranges_omitted", std::uint64_t{0}) + 1;
                }
            }
            if (first_revision == 0) {
                first_revision = record.revision;
                first_source = record.source_utc_ms;
            }
            last_revision = record.revision;
            last_source = record.source_utc_ms;
            previous_source = record.source_utc_ms;
            ++added_records;
            generated_records = generated_records && ValidatedRecords().Contains(
                {Sha256Raw(record.jsonl), record.revision, record.revision, record.generation});
            payload += record.jsonl;
            if (payload.size() > kMaximumSegmentBytes) {
                result.reason = "segment_too_large";
                return result;
            }
        }
        if (!payload.empty()) {
            if (payload.size() > maximum_report_bytes) {
                result.reason = "report_budget_too_small";
                return result;
            }
            const auto name = SegmentName(last_revision);
            segment_path = directory / name;
            segment_temp = directory / (name + ".tmp");
            const auto digest = Sha256Raw(payload);
            const auto hash = HexEncodeSha256(digest);
            // Concatenating independently verified JSONL records preserves
            // their row boundaries. Disk bytes are still reread and hashed by
            // InspectTelemetryCheckpoint after the atomic commit.
            if (generated_records)
                ValidatedSegments().Remember({digest, first_revision, last_revision, final.generation});
            manifest["segments"].push_back({
                {"file", name}, {"size_bytes", payload.size()}, {"sha256", hash},
                {"first_revision", first_revision}, {"last_revision", last_revision},
                {"record_count", added_records},
                {"first_source_utc_ms", first_source},
                {"last_source_utc_ms", last_source},
            });
            manifest["last_committed_revision"] = last_revision;
            manifest["record_count"] =
                manifest.value("record_count", std::uint64_t{0}) + added_records;
            std::uint64_t retained_bytes = 0;
            for (const auto& segment : manifest["segments"])
                retained_bytes += segment.at("size_bytes").get<std::uint64_t>();
            while (manifest["segments"].size() > 1 &&
                   (manifest["segments"].size() > kMaximumSegments ||
                    retained_bytes > maximum_report_bytes)) {
                const auto removed = manifest["segments"].front();
                obsolete_segments.push_back(removed.at("file").get<std::string>());
                if (const auto digest = DecodeHexSha256(removed.value("sha256", std::string{}))) {
                    obsolete_validations.push_back(Validated{
                        *digest,
                        removed.value("first_revision", std::uint64_t{0}),
                        removed.value("last_revision", std::uint64_t{0}),
                        final.generation,
                    });
                }
                retained_bytes -= removed.at("size_bytes").get<std::uint64_t>();
                manifest["pruned_records"] =
                    manifest.value("pruned_records", std::uint64_t{0}) +
                    removed.value("record_count", std::uint64_t{0});
                manifest["pruned_segments"] =
                    manifest.value("pruned_segments", std::uint64_t{0}) + 1;
                manifest["pruned_through_utc_ms"] =
                    removed.at("last_source_utc_ms").get<std::int64_t>();
                manifest["segments"].erase(manifest["segments"].begin());
            }
        }
        if (final.complete && final.revision <= last_revision)
            manifest["session_complete"] = true;
        manifest["integrity"] = {
            {"status", manifest.value("session_complete", false)
                ? "complete" : "checkpoint"},
            {"segment_count", manifest["segments"].size()},
        };
        const auto manifest_temp = directory / "manifest.json.tmp";
        std::filesystem::remove(manifest_temp, error);
        error.clear();
        if (!segment_temp.empty()) {
            std::filesystem::remove(segment_temp, error);
            error.clear();
        }
        const auto manifest_content = manifest.dump(2);
        if (manifest_content.size() > kMaximumManifestBytes) {
            result.reason = "manifest_write_failed";
            return result;
        }
        if (stopped()) return result;
        const auto used = OwnedBytes(root);
        if (!used || *used > maximum_history_bytes ||
            payload.size() + manifest_content.size() >
                maximum_history_bytes - *used) {
            result.reason = "history_budget_exceeded";
            return result;
        }
        if (stopped()) return result;
        if (!payload.empty()) {
            bool already_committed = false;
            if (std::filesystem::exists(segment_path)) {
                std::string existing;
                already_committed = ReadBounded(segment_path,
                    kMaximumSegmentBytes, existing) && existing == payload;
            }
            if (!already_committed) {
                if (!WriteText(segment_temp, payload) ||
                    !CommitManifest(segment_temp, segment_path, control)) {
                    result.reason = "segment_commit_failed";
                    return result;
                }
            }
        }
        if (stopped()) return result;
        if (!WriteText(manifest_temp, manifest_content)) {
            result.reason = "manifest_write_failed";
            return result;
        }
        if (control) control->BeforeManifest();
        if (stopped()) return result;
        if (!CommitManifest(manifest_temp, manifest_path, control)) {
            result.reason = "manifest_commit_failed";
            return result;
        }
        result.manifest_replaced = true;
        if (control) control->AfterManifest();
        if (stopped()) return result;
        bool obsolete_remove_failed = false;
        for (const auto& name : obsolete_segments) {
            if (stopped()) return result;
            error.clear();
#if defined(_WIN32)
            PosixRemoveFile(directory / name, error);
#else
            std::filesystem::remove(directory / name, error);
#endif
            if (error) obsolete_remove_failed = true;
        }
        for (const auto& dead : obsolete_validations) {
            ValidatedSegments().Forget(dead);
        }
        if (stopped()) return result;
        if (!manifest_existed || verified_state == nullptr ||
            obsolete_remove_failed || pre_status.orphan_files != 0 ||
            pre_status.failure.has_value()) {
            result.status = InspectTelemetryCheckpoint(directory);
        } else {
            result.status = BuildStatusFromCommittedManifest(
                directory, manifest, manifest_content.size());
        }
        result.success = result.status.valid;
        result.reason = result.success ? "checkpoint_committed" : result.status.reason;
        if (result.success && verified_state != nullptr &&
            result.status.orphan_files == 0 && !result.status.failure.has_value()) {
            PopulateVerifiedStateFromManifest(
                manifest_content, manifest, result.status, verified_state);
        } else if (verified_state != nullptr) {
            *verified_state = {};
        }
        return result;
    } catch (...) {
        result.reason = "checkpoint_exception";
        return result;
    }
}

} // namespace

bool TryVerifyTelemetryCheckpointFromState(
    const std::filesystem::path& report_directory,
    const TelemetryCheckpointVerifiedState& verified_state) {
    return TryVerifyTelemetryCheckpointFromStateImpl(
        report_directory, verified_state, nullptr);
}

bool CaptureVerifiedTelemetryCheckpointState(
    const std::filesystem::path& report_directory,
    const TelemetryCheckpointStatus& status,
    TelemetryCheckpointVerifiedState* verified_state) {
    if (!verified_state) return false;
    *verified_state = {};
    if (!status.valid || status.orphan_files != 0 || status.failure.has_value()) {
        return false;
    }
    try {
        std::string content;
        if (!ReadBounded(report_directory / "manifest.json",
                kMaximumManifestBytes, content)) {
            return false;
        }
        const auto manifest = Json::parse(content);
        if (!manifest.contains("segments") || !manifest["segments"].is_array()) {
            return false;
        }
        PopulateVerifiedStateFromManifest(
            content, manifest, status, verified_state);
        if (!TryVerifyTelemetryCheckpointFromStateImpl(
                report_directory, *verified_state, nullptr)) {
            *verified_state = {};
            return false;
        }
        return true;
    } catch (...) {
        *verified_state = {};
        return false;
    }
}

TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    std::string_view anonymous_session_id,
    const std::vector<TelemetryCheckpointRecord>& records,
    std::uint64_t maximum_report_bytes,
    std::string_view process_run_id,
    std::uint64_t maximum_history_bytes,
    const TelemetryCheckpointControl* control, TelemetryCheckpointWork* work) {
    return AppendTelemetryCheckpoint(
        root, anonymous_session_id, records, maximum_report_bytes,
        process_run_id, maximum_history_bytes, control, work, nullptr);
}

TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    std::string_view anonymous_session_id,
    const std::vector<TelemetryCheckpointRecord>& records,
    std::uint64_t maximum_report_bytes,
    std::string_view process_run_id,
    std::uint64_t maximum_history_bytes,
    const TelemetryCheckpointControl* control, TelemetryCheckpointWork* work,
    TelemetryCheckpointVerifiedState* verified_state) {
    auto result = AppendTelemetryCheckpointCore(
        root, anonymous_session_id, records, maximum_report_bytes,
        process_run_id, maximum_history_bytes, control, work, verified_state);
    if (!result.success && verified_state != nullptr) {
        *verified_state = {};
    }
    return result;
}

std::optional<std::uint64_t> TelemetryHistoryOwnedBytes(
    const std::filesystem::path& root) {
    return OwnedBytes(root);
}

bool PersistTelemetryLossRanges(
    const std::filesystem::path& root,
    const std::vector<TelemetryLossRange>& losses,
    std::uint64_t maximum_history_bytes) {
    if (losses.empty()) return true;
    for (const auto& loss : losses)
        if (!IsOpaqueId(loss.anonymous_session_id) ||
            loss.dropped_records == 0 || loss.first_revision == 0 ||
            loss.last_revision < loss.first_revision) return false;
    try {
        std::error_code error;
        const bool root_exists = std::filesystem::exists(root, error);
        if (error || (root_exists &&
            std::filesystem::is_symlink(root, error)) || error) return false;
        std::filesystem::create_directories(root, error);
        if (error) return false;
        WriterLease lease(root, L"store.lock");
        if (!lease.acquired()) return false;
        const auto path = root / "losses-v1.json";
        const auto temp = root / "losses-v1.json.tmp";
        Json entries = Json::array();
        std::uint64_t omitted_reports = 0;
        std::uint64_t omitted_records = 0;
        const bool exists = std::filesystem::exists(path, error);
        if (error) return false;
        if (exists) {
            std::string existing;
            if (!ReadBounded(path, 64 * 1024, existing)) return false;
            const auto saved = Json::parse(existing);
            if (!saved.is_object() ||
                saved.value("schema", std::string{}) !=
                    "cohavora-telemetry-losses" ||
                saved.value("schema_version", 0u) != 1u ||
                !saved.contains("sessions") ||
                !saved["sessions"].is_array() ||
                saved["sessions"].size() > 128) return false;
            omitted_reports = saved.value("omitted_reports", std::uint64_t{0});
            omitted_records = saved.value("omitted_records", std::uint64_t{0});
            for (const auto& item : saved["sessions"]) {
                const auto id = item.at("anonymous_session_id").get<std::string>();
                const auto count = item.at("dropped_records").get<std::uint64_t>();
                const auto first = item.at("first_revision").get<std::uint64_t>();
                const auto last = item.at("last_revision").get<std::uint64_t>();
                if (!IsOpaqueId(id) || count == 0 || first == 0 || last < first)
                    return false;
                entries.push_back({
                    {"anonymous_session_id", id}, {"dropped_records", count},
                    {"first_revision", first}, {"last_revision", last},
                    {"first_source_utc_ms", item.value(
                        "first_source_utc_ms", std::int64_t{0})},
                    {"last_source_utc_ms", item.value(
                        "last_source_utc_ms", std::int64_t{0})},
                });
            }
        }
        for (const auto& loss : losses) {
            const auto found = std::find_if(entries.begin(), entries.end(),
                [&](const Json& item) {
                    return item.value("anonymous_session_id", std::string{}) ==
                        loss.anonymous_session_id;
                });
            if (found == entries.end()) {
                if (entries.size() == 128) {
                    omitted_reports = SaturatingAdd(omitted_reports, 1);
                    omitted_records = SaturatingAdd(omitted_records,
                        loss.dropped_records);
                    continue;
                }
                entries.push_back({
                    {"anonymous_session_id", loss.anonymous_session_id},
                    {"dropped_records", loss.dropped_records},
                    {"first_revision", loss.first_revision},
                    {"last_revision", loss.last_revision},
                    {"first_source_utc_ms", loss.first_source_utc_ms},
                    {"last_source_utc_ms", loss.last_source_utc_ms},
                });
                continue;
            }
            (*found)["dropped_records"] = SaturatingAdd(
                found->at("dropped_records").get<std::uint64_t>(),
                loss.dropped_records);
            (*found)["first_revision"] = (std::min)(
                found->at("first_revision").get<std::uint64_t>(),
                loss.first_revision);
            (*found)["last_revision"] = (std::max)(
                found->at("last_revision").get<std::uint64_t>(),
                loss.last_revision);
            (*found)["first_source_utc_ms"] = (std::min)(
                found->at("first_source_utc_ms").get<std::int64_t>(),
                loss.first_source_utc_ms);
            (*found)["last_source_utc_ms"] = (std::max)(
                found->at("last_source_utc_ms").get<std::int64_t>(),
                loss.last_source_utc_ms);
        }
        const Json output{
            {"schema", "cohavora-telemetry-losses"},
            {"schema_version", 1},
            {"omitted_reports", omitted_reports},
            {"omitted_records", omitted_records},
            {"sessions", entries},
        };
        const auto content = output.dump(2);
        if (content.size() > 64 * 1024) return false;
        std::filesystem::remove(temp, error);
        error.clear();
        const auto used = OwnedBytes(root);
        if (!used || *used > maximum_history_bytes ||
            content.size() > maximum_history_bytes - *used) return false;
        return WriteText(temp, content) && CommitManifest(temp, path);
    } catch (...) { return false; }
}

bool ClearTelemetryLossSummary(const std::filesystem::path& root) {
    try {
        std::error_code error;
        const bool exists = std::filesystem::exists(root, error);
        if (error) return false;
        if (!exists) return true;
        if (std::filesystem::is_symlink(root, error) || error ||
            !std::filesystem::is_directory(root, error) || error) return false;
        WriterLease lease(root, L"store.lock");
        if (!lease.acquired()) return false;
        for (const auto* name : {"losses-v1.json", "losses-v1.json.tmp"}) {
            const auto path = root / name;
            const bool present = std::filesystem::exists(path, error);
            if (error) return false;
            if (!present) continue;
            if (std::filesystem::is_symlink(path, error) || error ||
                !std::filesystem::is_regular_file(path, error) || error)
                return false;
            std::filesystem::remove(path, error);
            if (error) return false;
        }
        return true;
    } catch (...) { return false; }
}

TelemetryCheckpointResult AppendTelemetryCheckpoint(
    const std::filesystem::path& root,
    const std::vector<SafeTelemetryRecordPtr>& records,
    std::uint64_t maximum_report_bytes) {
    TelemetryCheckpointResult result;
    result.reason = "no_records";
    if (records.empty() || !records.back()) return result;
    const auto& last = *records.back();
    std::vector<TelemetryCheckpointRecord> safe;
    safe.reserve(records.size());
    for (const auto& record : records) {
        if (!record || record->anonymous_session_id != last.anonymous_session_id ||
            record->snapshot.session_generation != last.snapshot.session_generation ||
            record->schema_version != kTelemetryReportSchemaVersion ||
            record->definition_version != kTelemetryDefinitionVersion) {
            result.reason = "incompatible_record_set";
            return result;
        }
        safe.push_back(MakeTelemetryCheckpointRecord(*record));
    }
    return AppendTelemetryCheckpoint(root, last.anonymous_session_id,
                                     safe, maximum_report_bytes);
}

bool RemoveTelemetryCheckpoint(const std::filesystem::path& directory) {
    WriterLease root_lease(directory.parent_path(), L"store.lock");
    if (!root_lease.acquired()) return false;
    WriterLease lease(directory);
    if (!lease.acquired() || !InspectTelemetryCheckpoint(directory).valid)
        return false;
    try {
        std::string content;
        if (!ReadBounded(directory / "manifest.json", kMaximumManifestBytes, content))
            return false;
        const auto manifest = Json::parse(content);
        const auto generation = manifest.value("session_generation", std::uint64_t{0});
        std::set<std::string> segments;
        std::vector<Validated> removed_validations;
        for (const auto& segment : manifest.at("segments")) {
            const auto file = segment.at("file").get<std::string>();
            if (file != SegmentName(segment.at("last_revision").get<std::uint64_t>()))
                return false;
            segments.insert(file);
            if (const auto digest = DecodeHexSha256(segment.value("sha256", std::string{}))) {
                removed_validations.push_back(Validated{
                    *digest,
                    segment.value("first_revision", std::uint64_t{0}),
                    segment.value("last_revision", std::uint64_t{0}),
                    generation,
                });
            }
        }
        std::error_code error;
        {
            for (std::filesystem::directory_iterator it(directory, error), end;
                 !error && it != end; it.increment(error)) {
                const auto file = it->path().filename().string();
                if (!IsOwnedFile(file) || file == "writer.lock") continue;
                if (it->is_symlink(error) || error ||
                    !it->is_regular_file(error) || error) return false;
                if (file != "manifest.json" && !segments.contains(file) &&
                    file != "manifest.json.tmp" &&
                    !(file.size() > 4 && file.ends_with(".tmp") &&
                      IsSegmentFile(std::string_view(file).substr(0, file.size() - 4))))
                    return false;
                std::filesystem::remove(it->path(), error);
                if (error) return false;
            }
        }
        if (error) return false;
        lease.Release();
        std::filesystem::remove(directory / "writer.lock", error);
        if (error) return false;
        error.clear();
        std::filesystem::remove(directory, error);
        const bool removed = !std::filesystem::exists(directory / "manifest.json");
        if (removed) {
            for (const auto& dead : removed_validations) {
                ValidatedSegments().Forget(dead);
            }
        }
        return removed;
    } catch (...) {
        return false;
    }
}

bool PruneTelemetryCheckpointOrphans(const std::filesystem::path& directory) {
    if (!InspectTelemetryCheckpoint(directory).valid) return false;
    WriterLease root_lease(directory.parent_path(), L"store.lock");
    if (!root_lease.acquired()) return false;
    WriterLease lease(directory);
    if (!lease.acquired()) return false;
    try {
        std::string content;
        if (!ReadBounded(directory / "manifest.json", kMaximumManifestBytes, content))
            return false;
        const auto manifest = Json::parse(content);
        std::set<std::string> retained;
        for (const auto& segment : manifest.at("segments"))
            retained.insert(segment.at("file").get<std::string>());
        std::error_code error;
        for (std::filesystem::directory_iterator it(directory, error), end;
             !error && it != end; it.increment(error)) {
            const auto file = it->path().filename().string();
            if (!IsOwnedFile(file) || file == "manifest.json" ||
                file == "writer.lock" || retained.contains(file)) continue;
            if (it->is_symlink(error) || error ||
                !it->is_regular_file(error) || error) return false;
            std::filesystem::remove(it->path(), error);
            if (error) return false;
        }
        return !error;
    } catch (...) {
        return false;
    }
}

std::uint64_t TelemetryCheckpointArtifactBytes(
    const std::filesystem::path& directory) {
    std::error_code error;
    if (std::filesystem::is_symlink(directory, error) || error ||
        !std::filesystem::is_directory(directory, error) || error)
        return 0;
    std::uint64_t bytes = 0;
    for (std::filesystem::directory_iterator it(directory, error), end;
         !error && it != end; it.increment(error)) {
        if (!IsOwnedFile(it->path().filename().string()) ||
            it->is_symlink(error) || error ||
            !it->is_regular_file(error) || error) continue;
        bytes += it->file_size(error);
        if (error) return 0;
    }
    return error ? 0 : bytes;
}

bool DiscardCorruptTelemetryCheckpointArtifacts(
    const std::filesystem::path& directory) {
    try {
        const auto name = directory.filename().string();
        if (!name.starts_with(kDirectoryPrefix) ||
            !IsOpaqueId(std::string_view(name).substr(kDirectoryPrefix.size())))
            return false;
        const auto initial = InspectTelemetryCheckpoint(directory);
        if (initial.valid || initial.reason == "unsupported_version") return false;
        WriterLease root_lease(directory.parent_path(), L"store.lock");
        if (!root_lease.acquired()) return false;
        WriterLease lease(directory);
        if (!lease.acquired()) return false;
        const auto locked = InspectTelemetryCheckpoint(directory);
        if (locked.valid || locked.reason == "unsupported_version") return false;
        std::vector<std::filesystem::path> files;
        std::error_code error;
        for (std::filesystem::directory_iterator it(directory, error), end;
             !error && it != end; it.increment(error)) {
            if (!IsOwnedFile(it->path().filename().string()) ||
                it->path().filename() == "writer.lock") continue;
            if (it->is_symlink(error) || error ||
                !it->is_regular_file(error) || error) return false;
            files.push_back(it->path());
        }
        if (error) return false;
        for (const auto& file : files) {
            std::filesystem::remove(file, error);
            if (error) return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace livekit::telemetry
