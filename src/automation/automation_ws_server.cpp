// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/automation/automation_ws_server.h"
#include "src/core/wire_compatibility.h"
#include "src/telemetry/live_resources.h"
#if defined(__ANDROID__)
#include "src/rtc/android/media_resource_probe.h"
#include <malloc.h>
#endif
#if defined(__ANDROID__) || defined(__OHOS__)
#include <dirent.h>
#endif
#if defined(__OHOS__)
#include "src/rtc/ohos/ohos_render_probe.h"
#include <malloc.h>
#include <cctype>
#include <cstring>
#include <map>
#endif

#include <asio.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <utility>

#if defined(_WIN32)
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#include <time.h>
#endif

namespace cohavora::automation {
namespace {

unsigned long CurrentProcessId() noexcept {
#if defined(_WIN32)
    return static_cast<unsigned long>(_getpid());
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

#if defined(__ANDROID__) || defined(__OHOS__)
int CountSelfOpenFds() noexcept {
    DIR* dir = ::opendir("/proc/self/fd");
    if (!dir) {
        return -1;
    }
    int count = 0;
    while (struct dirent* entry = ::readdir(dir)) {
        const char* name = entry->d_name;
        if (!name || name[0] == '\0') continue;
        if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) {
            continue;
        }
        bool all_digits = true;
        for (const char* p = name; *p != '\0'; ++p) {
            if (*p < '0' || *p > '9') {
                all_digits = false;
                break;
            }
        }
        if (all_digits) {
            ++count;
        }
    }
    ::closedir(dir);
    return count > 0 ? (count - 1) : 0;
}

#if defined(__OHOS__)
const char* ClassifyFdTarget(std::string_view target) noexcept {
    if (target.find("dmabuf") != std::string_view::npos || target.find("dma_buf") != std::string_view::npos) return "dmabuf";
    if (target.find("sync_file") != std::string_view::npos || target.find("sw_sync") != std::string_view::npos) return "sync_file";
    if (target.find("eventfd") != std::string_view::npos) return "eventfd";
    if (target.find("ashmem") != std::string_view::npos) return "ashmem";
    if (target.find("memfd") != std::string_view::npos) return "memfd";
    if (target.find("eventpoll") != std::string_view::npos) return "epoll";
    if (target.find("timerfd") != std::string_view::npos) return "timerfd";
    if (target.find("socket:") != std::string_view::npos) return "socket";
    if (target.find("pipe:") != std::string_view::npos) return "pipe";
    if (target.find("binder") != std::string_view::npos) return "binder";
    if (target.rfind("/dev/", 0) == 0) return "dev_other";
    if (target.rfind("anon_inode:", 0) == 0) return "anon_inode_other";
    if (!target.empty() && target.front() == '/') return "file";
    return "other";
}

std::string SanitizeDiagLabel(std::string_view raw, bool allow_brackets) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 64u));
    for (char ch : raw) {
        if (out.size() >= 64u) break;
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (std::isalnum(uc) || ch == '/' || ch == '_' || ch == '.' || ch == '-' || ch == ':' ||
            (allow_brackets && (ch == '[' || ch == ']'))) {
            out.push_back(ch);
        } else if (ch == ' ' || ch == '\t') {
            out.push_back('_');
        }
    }
    return out.empty() ? std::string("other") : out;
}

void CollectSelfFdDetails(nlohmann::json& out_categories, nlohmann::json& out_dev_nodes) {
    out_categories = nlohmann::json::object();
    out_dev_nodes = nlohmann::json::object();
    DIR* dir = ::opendir("/proc/self/fd");
    if (!dir) return;
    std::map<std::string_view, int> counts;
    std::map<std::string, int> dev_counts;
    char link_path[64]{};
    char target[256]{};
    while (struct dirent* entry = ::readdir(dir)) {
        const char* name = entry->d_name;
        if (!name || name[0] == '\0') continue;
        bool all_digits = true;
        for (const char* p = name; *p != '\0'; ++p) {
            if (*p < '0' || *p > '9') {
                all_digits = false;
                break;
            }
        }
        if (!all_digits) continue;
        const int n = std::snprintf(link_path, sizeof(link_path), "/proc/self/fd/%s", name);
        if (n <= 0 || n >= static_cast<int>(sizeof(link_path))) continue;
        const ssize_t len = ::readlink(link_path, target, sizeof(target) - 1);
        if (len <= 0) {
            counts["unreadable"] += 1;
            continue;
        }
        target[len] = '\0';
        const std::string_view target_sv(target, static_cast<size_t>(len));
        counts[ClassifyFdTarget(target_sv)] += 1;
        if (target_sv.rfind("/dev/", 0) == 0 && target_sv.size() > 5) {
            dev_counts[SanitizeDiagLabel(target_sv.substr(5), false)] += 1;
        }
    }
    ::closedir(dir);
    for (const auto& [k, v] : counts) {
        out_categories[std::string(k)] = v;
    }
    for (const auto& [k, v] : dev_counts) {
        out_dev_nodes[k] = v;
    }
}

std::string LowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

std::string ExtractSmapsPathname(const std::string& header) {
    // Format: start-end perms offset dev inode [pathname...]
    int fields = 0;
    size_t pos = 0;
    const size_t n = header.size();
    while (pos < n && fields < 5) {
        while (pos < n && (header[pos] == ' ' || header[pos] == '\t')) ++pos;
        while (pos < n && header[pos] != ' ' && header[pos] != '\t') ++pos;
        ++fields;
    }
    while (pos < n && (header[pos] == ' ' || header[pos] == '\t')) ++pos;
    return pos >= n ? std::string() : header.substr(pos);
}

const char* ClassifySmapsVma(const std::string& raw_path) noexcept {
    if (raw_path.empty()) return "anon_unnamed";
    const std::string path = LowerAscii(raw_path);
    if (path.find("jemalloc") != std::string::npos) return "jemalloc";
    if (path.find("libc_malloc") != std::string::npos) return "libc_malloc";
    if (path.find("scudo") != std::string::npos) return "scudo";
    if (path == "[heap]") return "heap";
    if (path.find("dgles") != std::string::npos || path.find("libegl") != std::string::npos ||
        path.find("libgles") != std::string::npos || path.find("mesa") != std::string::npos ||
        path.find("swiftshader") != std::string::npos) {
        return "dgles_gl";
    }
    if (path.find("libcohavora") != std::string::npos) return "cohavora_so";
    if (path.rfind("[stack", 0) == 0 || path.find("[anon:stack") != std::string::npos) return "stack";
    if (path.rfind("[anon:", 0) == 0) return "anon_named_other";
    return "other_mapped";
}

void CollectSelfSmapsDetails(nlohmann::json& out_buckets,
                             nlohmann::json& out_anon_names,
                             nlohmann::json& out_brk_diag) {
    out_buckets = nlohmann::json::object();
    out_anon_names = nlohmann::json::object();
    out_brk_diag = nlohmann::json::object();
    std::ifstream smaps("/proc/self/smaps");
    if (!smaps.is_open()) return;
    std::map<std::string_view, unsigned long long> buckets;
    std::map<std::string, unsigned long long> anon_names;
    const char* cur_bucket = "anon_unnamed";
    std::string cur_label = "<unnamed>";
    bool track_label = true;
    bool in_brk = false;
    bool in_meta = false;
    unsigned long long brk_vma_count = 0;
    unsigned long long brk_size_kb = 0;
    unsigned long long brk_rss_kb = 0;
    unsigned long long brk_private_dirty_kb = 0;
    unsigned long long brk_private_clean_kb = 0;
    unsigned long long brk_lazy_free_kb = 0;
    unsigned long long meta_private_dirty_kb = 0;
    std::string line;
    while (std::getline(smaps, line)) {
        if (!line.empty() && std::isxdigit(static_cast<unsigned char>(line[0]))) {
            const size_t dash = line.find('-');
            const size_t space = line.find(' ');
            const size_t colon = line.find(':');
            if (dash != std::string::npos && space != std::string::npos &&
                dash < space && (colon == std::string::npos || colon > space)) {
                const std::string raw_path = ExtractSmapsPathname(line);
                cur_bucket = ClassifySmapsVma(raw_path);
                in_brk = (raw_path == "[anon:native_heap:brk]");
                in_meta = (raw_path == "[anon:native_heap:meta]");
                if (in_brk) {
                    ++brk_vma_count;
                }
                if (raw_path.empty()) {
                    cur_label = "<unnamed>";
                    track_label = true;
                } else if (raw_path.rfind("[anon:", 0) == 0 ||
                           raw_path.rfind("[heap", 0) == 0 ||
                           raw_path.rfind("[stack", 0) == 0 ||
                           raw_path.rfind("/dev/", 0) == 0) {
                    cur_label = SanitizeDiagLabel(raw_path, true);
                    track_label = true;
                } else {
                    track_label = false;
                }
                continue;
            }
        }
        unsigned long long kb = 0;
        if (line.compare(0, 5, "Size:") == 0) {
            if (in_brk && std::sscanf(line.c_str(), "Size: %llu kB", &kb) == 1) {
                brk_size_kb += kb;
            }
        } else if (line.compare(0, 4, "Rss:") == 0) {
            if (in_brk && std::sscanf(line.c_str(), "Rss: %llu kB", &kb) == 1) {
                brk_rss_kb += kb;
            }
        } else if (line.compare(0, 14, "Private_Clean:") == 0) {
            if (in_brk && std::sscanf(line.c_str(), "Private_Clean: %llu kB", &kb) == 1) {
                brk_private_clean_kb += kb;
            }
        } else if (line.compare(0, 9, "LazyFree:") == 0) {
            if (in_brk && std::sscanf(line.c_str(), "LazyFree: %llu kB", &kb) == 1) {
                brk_lazy_free_kb += kb;
            }
        } else if (line.compare(0, 14, "Private_Dirty:") == 0) {
            if (std::sscanf(line.c_str(), "Private_Dirty: %llu kB", &kb) == 1 && kb > 0) {
                buckets[cur_bucket] += kb;
                if (track_label) {
                    anon_names[cur_label] += kb;
                }
                if (in_brk) {
                    brk_private_dirty_kb += kb;
                } else if (in_meta) {
                    meta_private_dirty_kb += kb;
                }
            }
        }
    }
    out_brk_diag = {
        {"vmaCount", brk_vma_count},
        {"sizeKb", brk_size_kb},
        {"rssKb", brk_rss_kb},
        {"privateDirtyKb", brk_private_dirty_kb},
        {"privateCleanKb", brk_private_clean_kb},
        {"lazyFreeKb", brk_lazy_free_kb},
        {"metaPrivateDirtyKb", meta_private_dirty_kb}
    };
    for (const auto& [k, v] : buckets) {
        if (v > 0) out_buckets[std::string(k)] = v;
    }
    std::vector<std::pair<std::string, unsigned long long>> sorted_names;
    sorted_names.reserve(anon_names.size());
    for (const auto& [k, v] : anon_names) {
        if (v >= 32ULL) {
            sorted_names.emplace_back(k, v);
        }
    }
    std::sort(sorted_names.begin(), sorted_names.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    const size_t limit = std::min<size_t>(sorted_names.size(), 24u);
    for (size_t i = 0; i < limit; ++i) {
        out_anon_names[sorted_names[i].first] = sorted_names[i].second;
    }
}
#endif
#endif

bool WriteReadyFileAtomically(
    const std::string& path_utf8,
    std::uint16_t port,
    std::string* error_out) {
    if (path_utf8.empty()) {
        return true;
    }
    std::error_code ec;
    const auto* u8_ptr = reinterpret_cast<const char8_t*>(path_utf8.data());
    const std::filesystem::path target(std::u8string_view(u8_ptr, path_utf8.size()));
    if (!target.is_absolute()) {
        if (error_out) {
            *error_out = "Automation WS ready file path must be absolute.";
        }
        return false;
    }
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            if (error_out) {
                *error_out = "Failed to create ready file directory.";
            }
            return false;
        }
    }
    const std::filesystem::path temp_path =
        parent / (target.filename().native() +
                  std::filesystem::path(".tmp." + std::to_string(CurrentProcessId())).native());

    const nlohmann::json content{
        {"port", port},
        {"pid", CurrentProcessId()},
        {"rpcVersion", kProtocolRpcVersion}
    };
    {
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            if (error_out) {
                *error_out = "Failed to open temporary ready file for writing.";
            }
            return false;
        }
        const std::string dumped =
            content.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
        out.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(temp_path, ec);
            if (error_out) {
                *error_out = "Failed while writing temporary ready file.";
            }
            return false;
        }
    }

#if defined(_WIN32)
    if (!::MoveFileExW(
            temp_path.c_str(),
            target.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temp_path, ec);
        if (error_out) {
            *error_out = "Failed to atomically replace ready file.";
        }
        return false;
    }
#else
    std::filesystem::rename(temp_path, target, ec);
    if (ec) {
        std::filesystem::remove(temp_path, ec);
        if (error_out) {
            *error_out = "Failed to atomically rename ready file.";
        }
        return false;
    }
#endif
    return true;
}

std::string SafeDumpJson(const nlohmann::json& doc) {
    return doc.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

class CompletionGuard final {
public:
    explicit CompletionGuard(std::function<void(RequestOutcome)> fn)
        : fn_(std::move(fn)) {}

    ~CompletionGuard() {
        if (!completed_.exchange(true, std::memory_order_acq_rel) && fn_) {
            fn_(RequestOutcome::Failure(
                RequestStatusCode::InternalError,
                "Request handler exited without completing."));
        }
    }

    void Complete(RequestOutcome outcome) {
        if (!completed_.exchange(true, std::memory_order_acq_rel) && fn_) {
            auto cb = std::move(fn_);
            cb(std::move(outcome));
        }
    }

private:
    std::atomic<bool> completed_{false};
    std::function<void(RequestOutcome)> fn_;
};

} // namespace

struct AutomationWsServer::Impl {
    asio::io_context io_ctx;
    asio::ip::tcp::acceptor acceptor{io_ctx};
    asio::steady_timer shutdown_timer{io_ctx};
    asio::executor_work_guard<asio::io_context::executor_type> work_guard{io_ctx.get_executor()};
};

class AutomationWsServer::ClientSession final
    : public std::enable_shared_from_this<AutomationWsServer::ClientSession> {
public:
    ClientSession(
        AutomationWsServer& owner,
        asio::ip::tcp::socket socket,
        std::string secret,
        std::uint32_t auth_timeout_ms)
        : owner_(owner)
        , socket_(std::move(socket))
        , strand_(asio::make_strand(socket_.get_executor()))
        , auth_timer_(strand_)
        , secret_(std::move(secret))
        , auth_timeout_ms_(auth_timeout_ms) {}

    ~ClientSession() {
        ScrubString(secret_);
        ScrubString(expected_auth_);
        ScrubString(http_buffer_);
        ClearOutboundQueue();
        decoder_.ReleaseMemory();
    }

    void Start() {
        auto self = shared_from_this();
        asio::dispatch(strand_, [self] {
            if (self->closed_) {
                return;
            }
            self->auth_timer_.expires_after(std::chrono::milliseconds(self->auth_timeout_ms_));
            self->auth_timer_.async_wait([weak = std::weak_ptr<ClientSession>(self)](const asio::error_code& ec) {
                if (ec) {
                    return;
                }
                if (auto s = weak.lock()) {
                    if (!s->closed_ && !s->identified_) {
                        s->CloseWithCode(kObsCloseAuthFailed, "Authentication timeout.");
                    }
                }
            });
            self->ReadHttpHandshake();
        });
    }

    void CloseFromServer(std::uint16_t code, std::string reason) {
        auto self = shared_from_this();
        asio::post(strand_, [self, code, reason = std::move(reason)] {
            self->CloseWithCode(code, reason);
        });
    }

    void ForceTerminateFromServer() {
        auto self = shared_from_this();
        asio::post(strand_, [self] {
            self->TerminateNow();
        });
    }

    void QueuePreencodedEvent(EventSubscription category, const std::string& wire_frame) {
        auto self = shared_from_this();
        asio::post(strand_, [self, category, wire_frame] {
            if (self->closed_ || !self->upgraded_ || !self->identified_) {
                return;
            }
            if ((self->subscriptions_ & static_cast<std::uint32_t>(category)) == 0) {
                return;
            }
            self->EnqueueFrame(wire_frame);
        });
    }

    [[nodiscard]] bool IsIdentifiedAndSubscribed(std::uint32_t* out_mask = nullptr) const noexcept {
        if (out_mask) {
            *out_mask = identified_.load(std::memory_order_acquire)
                ? subscriptions_atomic_.load(std::memory_order_acquire)
                : 0u;
        }
        return identified_.load(std::memory_order_acquire);
    }

private:
    struct OutboundRing {
        std::vector<std::string> slots;
        std::size_t head = 0;
        std::size_t count = 0;
        std::size_t total_bytes = 0;
    };

    void ClearOutboundQueue() noexcept {
        std::vector<std::string>{}.swap(outbound_.slots);
        outbound_.head = 0;
        outbound_.count = 0;
        outbound_.total_bytes = 0;
    }

    void ReadHttpHandshake() {
        if (closed_) {
            return;
        }
        auto self = shared_from_this();
        socket_.async_read_some(
            asio::buffer(read_scratch_),
            asio::bind_executor(strand_, [self](const asio::error_code& ec, std::size_t bytes_transferred) {
                if (ec || self->closed_) {
                    self->TerminateNow();
                    return;
                }
                if (self->http_buffer_.size() + bytes_transferred > kMaxInboundHttpHeaderBytes) {
                    self->SendRawHttpAndClose(BuildHttpErrorResponse(431, "HTTP headers too large."));
                    return;
                }
                self->http_buffer_.append(
                    reinterpret_cast<const char*>(self->read_scratch_.data()),
                    bytes_transferred);

                const std::size_t header_end = self->http_buffer_.find("\r\n\r\n");
                if (header_end == std::string::npos) {
                    self->ReadHttpHandshake();
                    return;
                }

                const std::string_view raw_headers(self->http_buffer_.data(), header_end + 4);
                const HttpUpgradeRequest req = ParseHttpUpgradeRequest(raw_headers);
                if (!req.valid) {
                    self->SendRawHttpAndClose(BuildHttpErrorResponse(400, req.error_reason));
                    return;
                }
                if (!IsLoopbackWebSocketRequest(req)) {
                    self->SendRawHttpAndClose(BuildHttpErrorResponse(403, "Forbidden Host or Origin header."));
                    return;
                }

                std::string leftover;
                if (header_end + 4 < self->http_buffer_.size()) {
                    leftover = self->http_buffer_.substr(header_end + 4);
                }
                ScrubString(self->http_buffer_);

                const std::string salt = GenerateRandomBase64(16);
                const std::string challenge = GenerateRandomBase64(16);
                self->expected_auth_ = ComputeObsAuthResponse(self->secret_, salt, challenge);
                ScrubString(self->secret_);
                if (salt.empty() || challenge.empty() || self->expected_auth_.empty()) {
                    self->SendRawHttpAndClose(BuildHttpErrorResponse(503, "Entropy unavailable."));
                    return;
                }

                self->upgraded_ = true;
                const std::string http_resp = BuildHttpUpgradeResponse(req.sec_websocket_key);
                const std::string hello_frame = EncodeServerFrame(
                    0x1u,
                    SafeDumpJson(MakeHelloEnvelope(salt, challenge)));

                self->EnqueueRawBytes(http_resp);
                self->EnqueueFrame(hello_frame);

                if (!leftover.empty()) {
                    self->ProcessIncomingWebSocketBytes(
                        reinterpret_cast<const std::uint8_t*>(leftover.data()),
                        leftover.size());
                }
                if (!self->closed_) {
                    self->ReadWebSocketFrames();
                }
            }));
    }

    void SendRawHttpAndClose(std::string response) {
        if (closed_) {
            return;
        }
        closing_ = true;
        auto buf = std::make_shared<std::string>(std::move(response));
        auto self = shared_from_this();
        asio::async_write(
            socket_,
            asio::buffer(*buf),
            asio::bind_executor(strand_, [self, buf](const asio::error_code&, std::size_t) {
                self->TerminateNow();
            }));
    }

    void ReadWebSocketFrames() {
        if (closed_ || closing_) {
            return;
        }
        auto self = shared_from_this();
        socket_.async_read_some(
            asio::buffer(read_scratch_),
            asio::bind_executor(strand_, [self](const asio::error_code& ec, std::size_t bytes_transferred) {
                if (ec || self->closed_) {
                    self->TerminateNow();
                    return;
                }
                self->ProcessIncomingWebSocketBytes(self->read_scratch_.data(), bytes_transferred);
                if (!self->closed_ && !self->closing_) {
                    self->ReadWebSocketFrames();
                }
            }));
    }

    void ProcessIncomingWebSocketBytes(const std::uint8_t* data, std::size_t size) {
        std::vector<DecodedWsMessage> messages;
        const FrameFeedStatus feed_status = decoder_.Feed(data, size, messages, true, kMaxInboundFrameBytes);
        if (feed_status == FrameFeedStatus::MessageTooBig) {
            CloseWithCode(kWsCloseMessageTooBig, "Frame exceeds 64 KiB limit.");
            return;
        }
        if (feed_status == FrameFeedStatus::ProtocolError) {
            CloseWithCode(kWsCloseProtocolError, "Invalid WebSocket frame.");
            return;
        }
        for (const auto& msg : messages) {
            if (closed_ || closing_) {
                break;
            }
            if (msg.opcode == 0x8u) {
                CloseWithCode(kWsCloseNormal, {});
                return;
            }
            if (msg.opcode == 0x9u) {
                EnqueueFrame(EncodeServerFrame(0xAu, msg.payload));
                continue;
            }
            if (msg.opcode == 0xAu) {
                continue;
            }
            if (msg.opcode != 0x1u) {
                CloseWithCode(kWsCloseUnsupportedData, "Only text JSON frames are supported.");
                return;
            }
            HandleTextMessage(msg.payload);
        }
    }

    void HandleTextMessage(const std::string& payload) {
        nlohmann::json doc = cohavora::wire::ParseEnvelope(payload);
        if (doc.is_discarded() || !doc.is_object()) {
            CloseWithCode(kWsCloseProtocolError, "Expected JSON object.");
            return;
        }
        if (!doc.contains("op") || !doc["op"].is_number_unsigned() ||
            doc["op"].get<std::uint64_t>() > 255) {
            CloseWithCode(kWsCloseProtocolError, "Missing integer op field.");
            return;
        }
        const int op = doc["op"].get<int>();
        const nlohmann::json data =
            (doc.contains("d") && doc["d"].is_object()) ? doc["d"] : nlohmann::json::object();

        // Validate the entire batch before dispatching even the first request.
        const auto supported = [](const nlohmann::json& obj, bool inherited) {
            return cohavora::wire::Negotiate(obj, kProtocolRpcVersion, "rpcVersion", inherited) ==
                   cohavora::wire::Compatibility::Supported;
        };
        const bool identify = op == static_cast<int>(OpCode::Identify);
        if (!supported(doc, true) || !supported(data, !identify)) {
            CloseWithCode(kObsCloseUnsupportedRpc, "Unsupported RPC contract.");
            return;
        }
        if (op == static_cast<int>(OpCode::RequestBatch) && data.contains("requests") &&
            data["requests"].is_array()) {
            for (const auto& item : data["requests"]) {
                if (item.is_object() && !supported(item, true)) {
                    CloseWithCode(kObsCloseUnsupportedRpc, "Unsupported batch contract.");
                    return;
                }
            }
        }

        switch (op) {
        case static_cast<int>(OpCode::Identify):
            HandleIdentify(data);
            break;
        case static_cast<int>(OpCode::Reidentify):
            HandleReidentify(data);
            break;
        case static_cast<int>(OpCode::Request):
            HandleRequest(data);
            break;
        case static_cast<int>(OpCode::RequestBatch):
            HandleRequestBatch(data);
            break;
        default:
            CloseWithCode(kWsCloseProtocolError, "Unsupported op code.");
            break;
        }
    }

    void HandleIdentify(const nlohmann::json& data) {
        if (identified_.load(std::memory_order_acquire)) {
            CloseWithCode(kObsCloseAlreadyIdentified, "Client already identified.");
            return;
        }
        if (!data.contains("authentication") || !data["authentication"].is_string()) {
            CloseWithCode(kObsCloseAuthFailed, "Missing authentication string.");
            return;
        }
        const std::string supplied = data["authentication"].get<std::string>();
        const bool auth_ok = !expected_auth_.empty() && ConstantTimeEquals(supplied, expected_auth_);
        ScrubString(expected_auth_);
        if (!auth_ok) {
            CloseWithCode(kObsCloseAuthFailed, "Authentication failed.");
            return;
        }

        auth_timer_.cancel();
        std::uint32_t subs = static_cast<std::uint32_t>(EventSubscription::DefaultLowVolume);
        if (data.contains("eventSubscriptions") && data["eventSubscriptions"].is_number_unsigned()) {
            subs = data["eventSubscriptions"].get<std::uint32_t>();
        } else if (data.contains("eventSubscriptions") && data["eventSubscriptions"].is_number_integer()) {
            const auto signed_val = data["eventSubscriptions"].get<std::int64_t>();
            if (signed_val >= 0) {
                subs = static_cast<std::uint32_t>(signed_val);
            }
        }
        subscriptions_ = subs;
        subscriptions_atomic_.store(subs, std::memory_order_release);
        identified_.store(true, std::memory_order_release);
        owner_.RecomputeSubscriptionMask();

        EnqueueFrame(EncodeServerFrame(0x1u, SafeDumpJson(MakeIdentifiedEnvelope(kProtocolRpcVersion))));
    }

    void HandleReidentify(const nlohmann::json& data) {
        if (!identified_.load(std::memory_order_acquire)) {
            CloseWithCode(kObsCloseNotIdentified, "Client not identified.");
            return;
        }
        if (data.contains("eventSubscriptions") && data["eventSubscriptions"].is_number_unsigned()) {
            subscriptions_ = data["eventSubscriptions"].get<std::uint32_t>();
        } else if (data.contains("eventSubscriptions") && data["eventSubscriptions"].is_number_integer()) {
            const auto signed_val = data["eventSubscriptions"].get<std::int64_t>();
            if (signed_val >= 0) {
                subscriptions_ = static_cast<std::uint32_t>(signed_val);
            }
        }
        subscriptions_atomic_.store(subscriptions_, std::memory_order_release);
        owner_.RecomputeSubscriptionMask();
        EnqueueFrame(EncodeServerFrame(0x1u, SafeDumpJson(MakeIdentifiedEnvelope(kProtocolRpcVersion))));
    }

    void HandleRequest(const nlohmann::json& data) {
        if (!identified_.load(std::memory_order_acquire)) {
            CloseWithCode(kObsCloseNotIdentified, "Client not identified.");
            return;
        }
        const std::string request_id =
            (data.contains("requestId") && data["requestId"].is_string())
            ? data["requestId"].get<std::string>()
            : std::string{};
        const std::string request_type =
            (data.contains("requestType") && data["requestType"].is_string())
            ? data["requestType"].get<std::string>()
            : std::string{};
        if (request_type.empty()) {
            EnqueueFrame(EncodeServerFrame(
                0x1u,
                SafeDumpJson(MakeRequestResponseEnvelope(
                    request_type,
                    request_id,
                    RequestStatusCode::MissingRequestType,
                    false,
                    "Missing requestType.",
                    nlohmann::json::object()))));
            return;
        }

        const nlohmann::json request_data =
            (data.contains("requestData") && data["requestData"].is_object())
            ? data["requestData"]
            : nlohmann::json::object();

        DispatchSingleRequest(
            request_type,
            request_data,
            [weak = std::weak_ptr<ClientSession>(shared_from_this()),
             request_type,
             request_id](RequestOutcome outcome) {
                auto self = weak.lock();
                if (!self) {
                    return;
                }
                asio::post(self->strand_, [self, request_type, request_id, outcome = std::move(outcome)] {
                    if (self->closed_ || self->closing_) {
                        return;
                    }
                    self->EnqueueFrame(EncodeServerFrame(
                        0x1u,
                        SafeDumpJson(MakeRequestResponseEnvelope(
                            request_type,
                            request_id,
                            outcome.code,
                            outcome.ok,
                            outcome.comment,
                            outcome.data))));
                });
            });
    }

    void HandleRequestBatch(const nlohmann::json& data) {
        if (!identified_.load(std::memory_order_acquire)) {
            CloseWithCode(kObsCloseNotIdentified, "Client not identified.");
            return;
        }
        const std::string batch_id =
            (data.contains("requestId") && data["requestId"].is_string())
            ? data["requestId"].get<std::string>()
            : std::string{};
        const bool halt_on_failure =
            data.contains("haltOnFailure") && data["haltOnFailure"].is_boolean() &&
            data["haltOnFailure"].get<bool>();

        if (!data.contains("requests") || !data["requests"].is_array() ||
            data["requests"].size() > kMaxBatchRequests) {
            nlohmann::json err = nlohmann::json::array();
            err.push_back(nlohmann::json{
                {"requestType", ""},
                {"requestStatus", {
                    {"result", false},
                    {"code", static_cast<int>(RequestStatusCode::InvalidRequestField)},
                    {"comment", "Invalid or oversized batch requests array."}
                }},
                {"responseData", nlohmann::json::object()}
            });
            EnqueueFrame(EncodeServerFrame(
                0x1u,
                SafeDumpJson(MakeRequestBatchResponseEnvelope(batch_id, err))));
            return;
        }

        struct BatchState {
            std::string batch_id;
            bool halt_on_failure = false;
            std::vector<nlohmann::json> items;
            nlohmann::json results = nlohmann::json::array();
            std::size_t index = 0;
        };

        auto state = std::make_shared<BatchState>();
        state->batch_id = batch_id;
        state->halt_on_failure = halt_on_failure;
        state->items.reserve(data["requests"].size());
        for (const auto& item : data["requests"]) {
            state->items.push_back(item);
        }

        if (state->items.empty()) {
            EnqueueFrame(EncodeServerFrame(
                0x1u,
                SafeDumpJson(MakeRequestBatchResponseEnvelope(batch_id, state->results))));
            return;
        }

        RunBatchStep(std::weak_ptr<ClientSession>(shared_from_this()), std::move(state));
    }

    template <typename BatchStateT>
    static void RunBatchStep(
        const std::weak_ptr<ClientSession>& weak,
        const std::shared_ptr<BatchStateT>& state) {
        auto self = weak.lock();
        if (!self || self->closed_ || self->closing_) {
            return;
        }
        if (state->index >= state->items.size()) {
            self->EnqueueFrame(EncodeServerFrame(
                0x1u,
                SafeDumpJson(MakeRequestBatchResponseEnvelope(state->batch_id, state->results))));
            return;
        }
        const auto& item = state->items[state->index];
        const std::string req_type =
            (item.is_object() && item.contains("requestType") && item["requestType"].is_string())
            ? item["requestType"].template get<std::string>()
            : std::string{};
        const nlohmann::json req_data =
            (item.is_object() && item.contains("requestData") && item["requestData"].is_object())
            ? item["requestData"]
            : nlohmann::json::object();

        auto finish_item = [weak, state, req_type](RequestOutcome outcome) {
            auto s = weak.lock();
            if (!s) {
                return;
            }
            asio::post(s->strand_, [weak, state, req_type, outcome = std::move(outcome)]() {
                auto s2 = weak.lock();
                if (!s2 || s2->closed_ || s2->closing_) {
                    return;
                }
                nlohmann::json status{
                    {"result", outcome.ok},
                    {"code", static_cast<int>(outcome.code)}
                };
                if (!outcome.comment.empty()) {
                    status["comment"] = outcome.comment;
                }
                nlohmann::json item_result{
                    {"requestType", req_type},
                    {"requestStatus", std::move(status)},
                    {"responseData", outcome.data.is_null() ? nlohmann::json::object() : outcome.data}
                };
                state->results.push_back(std::move(item_result));
                if (!outcome.ok && state->halt_on_failure) {
                    s2->EnqueueFrame(EncodeServerFrame(
                        0x1u,
                        SafeDumpJson(MakeRequestBatchResponseEnvelope(state->batch_id, state->results))));
                    return;
                }
                ++state->index;
                RunBatchStep(weak, state);
            });
        };

        if (req_type.empty()) {
            finish_item(RequestOutcome::Failure(
                RequestStatusCode::MissingRequestType,
                "Missing requestType."));
            return;
        }
        self->DispatchSingleRequest(req_type, req_data, std::move(finish_item));
    }

    void DispatchSingleRequest(
        std::string_view request_type,
        const nlohmann::json& request_data,
        CompleteFn complete) {
        if (!owner_.handler_) {
            complete(RequestOutcome::Failure(
                RequestStatusCode::UnsupportedRequestType,
                "No request handler registered."));
            return;
        }
        auto guard = std::make_shared<CompletionGuard>(std::move(complete));
        const bool is_diagnostics = (request_type == "GetProcessDiagnostics");
        const bool include_ohos_memory_details =
            is_diagnostics &&
            request_data.is_object() &&
            ((request_data.contains("includeMemoryDetails") &&
              request_data["includeMemoryDetails"].is_boolean() &&
              request_data["includeMemoryDetails"].get<bool>()) ||
             (request_data.contains("includeSmaps") &&
              request_data["includeSmaps"].is_boolean() &&
              request_data["includeSmaps"].get<bool>()));
        try {
            owner_.handler_(request_type, request_data, [guard, diagnostics = is_diagnostics, include_ohos_memory_details](RequestOutcome outcome) {
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
                if (diagnostics && outcome.ok && outcome.data.is_object()) {
                    using namespace livekit::telemetry;
                    outcome.data["liveResources"] = {
                        {"schema", 1},
                        {"rooms", LiveResource<Resource::Room>::Count()},
                        {"tracks", LiveResource<Resource::Track>::Count()},
                        {"videoDecoders", LiveResource<Resource::Decoder>::Count()},
                        {"videoRenderSinks", LiveResource<Resource::Renderer>::Count()},
                        {"ownedI420Frames", LiveResource<Resource::Frame>::Count()},
                        {"pooledI420Blocks", LiveResource<Resource::Storage>::Count()}
                    };
#if defined(__ANDROID__)
                    const auto read = [](const livekit::android::MediaResourceProbe& probe) {
                        return nlohmann::json{{"live", probe.live.load(std::memory_order_relaxed)},
                            {"acquired", probe.acquired.load(std::memory_order_relaxed)}};
                    };
                    const auto heap = mallinfo();
                    outcome.data["androidNative"] = {
                        {"mediaCodec", read(livekit::android::media_codecs)},
                        {"inputSurface", read(livekit::android::input_windows)},
                        {"hardwareBufferRefs", read(livekit::android::buffer_refs)},
                        {"readerSurface", read(livekit::android::reader_windows)},
                        {"hardwareBufferLeases", read(livekit::android::image_leases)},
                        {"allocatedBytes", heap.uordblks}, {"freeBytes", heap.fordblks},
                        {"mappedBytes", heap.hblkhd}
                    };
#endif
#if defined(__OHOS__)
                    const auto heap = mallinfo2();
                    nlohmann::json ohos_native{
                        {"allocatedBytes", heap.uordblks},
                        {"freeBytes", heap.fordblks},
                        {"mappedBytes", heap.hblkhd},
                        {"arenaBytes", heap.arena},
                        {"eglInits", livekit::ohos::render_probe::egl_inits.load(std::memory_order_relaxed)},
                        {"eglCleanups", livekit::ohos::render_probe::egl_cleanups.load(std::memory_order_relaxed)},
                        {"eglActive", livekit::ohos::render_probe::egl_active.load(std::memory_order_relaxed)},
                        {"registeredSlots", livekit::ohos::render_probe::registered_slots.load(std::memory_order_relaxed)},
                        {"trackedSlots", livekit::ohos::render_probe::tracked_slots.load(std::memory_order_relaxed)},
                        {"pendingCompletions", livekit::ohos::render_probe::pending_completions.load(std::memory_order_relaxed)}
                    };
                    if (include_ohos_memory_details) {
                        nlohmann::json fd_categories;
                        nlohmann::json dev_nodes;
                        CollectSelfFdDetails(fd_categories, dev_nodes);
                        nlohmann::json smaps_buckets;
                        nlohmann::json anon_names_kb;
                        nlohmann::json brk_diag;
                        CollectSelfSmapsDetails(smaps_buckets, anon_names_kb, brk_diag);
                        ohos_native["fdCategories"] = std::move(fd_categories);
                        ohos_native["devNodes"] = std::move(dev_nodes);
                        ohos_native["smapsPrivateDirtyKb"] = std::move(smaps_buckets);
                        ohos_native["anonNamesKb"] = std::move(anon_names_kb);
                        ohos_native["brkDiag"] = std::move(brk_diag);
                    }
                    outcome.data["ohosNative"] = std::move(ohos_native);
#endif
#if defined(__ANDROID__) || defined(__OHOS__)
                    if (!outcome.data.contains("openFdCount") ||
                        !outcome.data["openFdCount"].is_number_integer() ||
                        outcome.data["openFdCount"].get<int>() <= 0) {
                        const int fds = CountSelfOpenFds();
                        if (fds > 0) {
                            outcome.data["openFdCount"] = fds;
                        }
                    }
                    // The device shell may not read another process's /proc entries.
                    using Clock = std::chrono::steady_clock;
                    static const auto epoch = Clock::now().time_since_epoch().count();
                    timespec cpu{};
                    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu) == 0) {
                        auto& sample = outcome.data["processSample"];
                        sample["pid"] = CurrentProcessId();
                        sample["probeEpoch"] = epoch;
                        sample["elapsedSeconds"] = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
                        sample["cpuSeconds"] = static_cast<double>(cpu.tv_sec) + static_cast<double>(cpu.tv_nsec) / 1e9;
                        std::ifstream status("/proc/self/status");
                        std::string line;
                        while (std::getline(status, line)) {
                            if (line.compare(0, 6, "VmRSS:") != 0) continue;
                            unsigned long long kb{};
                            if (std::sscanf(line.c_str(), "VmRSS: %llu kB", &kb) == 1)
                                sample["rssBytes"] = kb * 1024;
                            break;
                        }
                    }
#endif
                }
#endif
                guard->Complete(std::move(outcome));
            });
        } catch (...) {
            guard->Complete(RequestOutcome::Failure(
                RequestStatusCode::InternalError,
                "Unhandled exception in request handler."));
        }
    }

    void EnqueueFrame(std::string frame) {
        EnqueueRawBytes(std::move(frame));
    }

    void EnqueueRawBytes(std::string bytes) {
        if (closed_) {
            return;
        }
        if (outbound_.count >= kMaxOutboundQueueMessages ||
            outbound_.total_bytes + bytes.size() > kMaxOutboundQueueBytes) {
            CloseWithCode(kWsClosePolicyViolation, "Outbound queue overflow.");
            return;
        }
        if (outbound_.slots.empty()) {
            outbound_.slots.resize(kMaxOutboundQueueMessages);
        }
        const std::size_t idx = (outbound_.head + outbound_.count) % outbound_.slots.size();
        outbound_.total_bytes += bytes.size();
        outbound_.slots[idx] = std::move(bytes);
        ++outbound_.count;
        if (!writing_) {
            StartNextWrite();
        }
    }

    void StartNextWrite() {
        if (closed_ || outbound_.count == 0) {
            writing_ = false;
            return;
        }
        writing_ = true;
        auto buf = std::make_shared<std::string>(std::move(outbound_.slots[outbound_.head]));
        outbound_.total_bytes -= buf->size();
        outbound_.head = (outbound_.head + 1) % outbound_.slots.size();
        --outbound_.count;
        auto self = shared_from_this();
        asio::async_write(
            socket_,
            asio::buffer(*buf),
            asio::bind_executor(strand_, [self, buf](const asio::error_code& ec, std::size_t) {
                if (ec || self->closed_) {
                    self->TerminateNow();
                    return;
                }
                if (self->outbound_.count > 0) {
                    self->StartNextWrite();
                } else {
                    self->writing_ = false;
                    if (self->closing_) {
                        self->TerminateNow();
                    }
                }
            }));
    }

    void CloseWithCode(std::uint16_t code, std::string_view reason) {
        if (closed_ || closing_) {
            return;
        }
        closing_ = true;
        auth_timer_.cancel();
        if (!upgraded_) {
            TerminateNow();
            return;
        }
        std::string close_frame = EncodeCloseFrame(code, reason);
        // Bypass normal queue limit if overflowing so close frame can flush or drop immediately.
        if (outbound_.count >= kMaxOutboundQueueMessages ||
            outbound_.total_bytes + close_frame.size() > kMaxOutboundQueueBytes) {
            TerminateNow();
            return;
        }
        EnqueueRawBytes(std::move(close_frame));
    }

    void TerminateNow() {
        if (closed_) {
            return;
        }
        closed_ = true;
        closing_ = true;
        identified_.store(false, std::memory_order_release);
        subscriptions_ = 0;
        subscriptions_atomic_.store(0, std::memory_order_release);
        auth_timer_.cancel();
        asio::error_code ec;
        socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
        socket_.close(ec);
        ClearOutboundQueue();
        decoder_.ReleaseMemory();
        owner_.UnregisterSession(this);
    }

    AutomationWsServer& owner_;
    asio::ip::tcp::socket socket_;
    asio::strand<asio::any_io_executor> strand_;
    asio::steady_timer auth_timer_;
    std::string secret_;
    std::string expected_auth_;
    std::uint32_t auth_timeout_ms_ = kDefaultAuthTimeoutMs;

    std::array<std::uint8_t, 8192> read_scratch_{};
    std::string http_buffer_;
    WsFrameDecoder decoder_;

    OutboundRing outbound_;
    bool upgraded_ = false;
    bool writing_ = false;
    bool closing_ = false;
    bool closed_ = false;
    std::atomic<bool> identified_{false};
    std::uint32_t subscriptions_ = 0;
    std::atomic<std::uint32_t> subscriptions_atomic_{0};
};

AutomationWsServer::AutomationWsServer() = default;

AutomationWsServer::~AutomationWsServer() {
    Stop();
}

bool AutomationWsServer::Start(
    ServerConfig config,
    RequestHandler handler,
    std::string* error_out) {
    if (running_.load(std::memory_order_acquire)) {
        if (error_out) {
            *error_out = "Automation WS server is already running.";
        }
        return false;
    }
    if (!ValidateLoopbackBindAddress(config.bind_address)) {
        if (error_out) {
            *error_out = "Automation WS server only permits loopback 127.0.0.1 bind.";
        }
        return false;
    }
    if (config.secret.empty()) {
        if (error_out) {
            *error_out = "Automation WS server requires a non-empty secret.";
        }
        return false;
    }
    if (config.max_clients == 0 || config.max_clients > 16) {
        if (error_out) {
            *error_out = "Invalid max_clients configuration.";
        }
        return false;
    }

    auto impl = std::make_shared<Impl>();
    asio::error_code ec;
    const asio::ip::address_v4 addr = asio::ip::make_address_v4(config.bind_address, ec);
    if (ec) {
        if (error_out) {
            *error_out = "Invalid loopback IPv4 address.";
        }
        return false;
    }
    const asio::ip::tcp::endpoint endpoint(addr, config.port);
    impl->acceptor.open(endpoint.protocol(), ec);
    if (ec) {
        if (error_out) {
            *error_out = "Failed to open TCP acceptor: " + ec.message();
        }
        return false;
    }
#if !defined(_WIN32)
    impl->acceptor.set_option(asio::ip::tcp::acceptor::reuse_address(true), ec);
#endif
    impl->acceptor.bind(endpoint, ec);
    if (ec) {
        if (error_out) {
            *error_out = "Failed to bind loopback port: " + ec.message();
        }
        return false;
    }
    impl->acceptor.listen(asio::socket_base::max_listen_connections, ec);
    if (ec) {
        if (error_out) {
            *error_out = "Failed to listen on loopback port: " + ec.message();
        }
        return false;
    }
    const auto local_ep = impl->acceptor.local_endpoint(ec);
    if (ec || local_ep.port() == 0) {
        if (error_out) {
            *error_out = "Failed to resolve bound port.";
        }
        return false;
    }

    if (!WriteReadyFileAtomically(config.ready_file_path, local_ep.port(), error_out)) {
        return false;
    }

    config_ = std::move(config);
    handler_ = std::move(handler);
    impl_ = std::move(impl);
    bound_port_.store(local_ep.port(), std::memory_order_release);
    subscription_mask_.store(0, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    DoAccept();
    io_thread_ = std::thread([this, io_impl = impl_] {
        for (;;) {
            try {
                io_impl->io_ctx.run();
                break;
            } catch (...) {
                if (!running_.load(std::memory_order_acquire) || io_impl->io_ctx.stopped()) {
                    break;
                }
            }
        }
    });
    return true;
}

void AutomationWsServer::Stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) {
        ScrubString(config_.secret);
        return;
    }
    bound_port_.store(0, std::memory_order_release);
    subscription_mask_.store(0, std::memory_order_release);

    auto active_impl = impl_;
    if (active_impl) {
        asio::post(active_impl->io_ctx, [this, active_impl] {
            asio::error_code ec;
            active_impl->acceptor.close(ec);

            std::vector<std::shared_ptr<ClientSession>> active;
            {
                std::lock_guard<std::mutex> lock(sessions_mutex_);
                active = sessions_;
            }
            if (active.empty()) {
                active_impl->work_guard.reset();
                return;
            }
            active_impl->shutdown_timer.expires_after(std::chrono::milliseconds(150));
            active_impl->shutdown_timer.async_wait([this, active_impl](const asio::error_code& timer_ec) {
                if (timer_ec) {
                    return;
                }
                std::vector<std::shared_ptr<ClientSession>> remaining;
                {
                    std::lock_guard<std::mutex> lock(sessions_mutex_);
                    remaining = sessions_;
                }
                for (const auto& s : remaining) {
                    s->ForceTerminateFromServer();
                }
                active_impl->work_guard.reset();
            });
        });
    }

    std::vector<std::shared_ptr<ClientSession>> snapshot;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        snapshot = sessions_;
    }
    for (const auto& session : snapshot) {
        session->CloseFromServer(kWsCloseGoingAway, "Server stopping.");
    }
    snapshot.clear();

    if (io_thread_.joinable()) {
        if (io_thread_.get_id() == std::this_thread::get_id()) {
            if (active_impl) {
                asio::error_code ec;
                active_impl->acceptor.close(ec);
                active_impl->shutdown_timer.cancel();
                active_impl->work_guard.reset();
                active_impl->io_ctx.stop();
            }
            io_thread_.detach();
        } else {
            io_thread_.join();
        }
    }

    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        std::vector<std::shared_ptr<ClientSession>>{}.swap(sessions_);
    }

    impl_.reset();
    handler_ = {};
    ScrubString(config_.secret);
}

void AutomationWsServer::PublishEvent(
    EventSubscription category,
    std::string_view event_type,
    const EventDataBuilder& builder) {
    if (!running_.load(std::memory_order_acquire) || !HasSubscribers(category) || !builder) {
        return;
    }

    std::vector<std::shared_ptr<ClientSession>> snapshot;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        if (sessions_.empty()) {
            return;
        }
        snapshot = sessions_;
    }

    const nlohmann::json event_data = builder();
    const std::string frame = EncodeServerFrame(
        0x1u,
        SafeDumpJson(MakeEventEnvelope(event_type, static_cast<std::uint32_t>(category), event_data)));

    for (const auto& session : snapshot) {
        session->QueuePreencodedEvent(category, frame);
    }
}

void AutomationWsServer::RecomputeSubscriptionMask() {
    std::uint32_t mask = 0;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        for (const auto& session : sessions_) {
            std::uint32_t session_mask = 0;
            if (session->IsIdentifiedAndSubscribed(&session_mask)) {
                mask |= session_mask;
            }
        }
    }
    subscription_mask_.store(mask, std::memory_order_release);
}

void AutomationWsServer::RegisterSession(const std::shared_ptr<ClientSession>& session) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    sessions_.push_back(session);
}

void AutomationWsServer::UnregisterSession(const ClientSession* session) {
    bool became_empty = false;
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        sessions_.erase(
            std::remove_if(sessions_.begin(), sessions_.end(),
                [session](const std::shared_ptr<ClientSession>& item) {
                    return item.get() == session;
                }),
            sessions_.end());
        became_empty = sessions_.empty();
    }
    RecomputeSubscriptionMask();
    auto active_impl = impl_;
    if (became_empty && !running_.load(std::memory_order_acquire) && active_impl) {
        asio::post(active_impl->io_ctx, [active_impl] {
            active_impl->shutdown_timer.cancel();
            active_impl->work_guard.reset();
        });
    }
}

void AutomationWsServer::DoAccept() {
    if (!running_.load(std::memory_order_acquire) || !impl_) {
        return;
    }
    impl_->acceptor.async_accept([this](const asio::error_code& ec, asio::ip::tcp::socket socket) {
        if (!running_.load(std::memory_order_acquire)) {
            return;
        }
        if (!ec) {
            bool allow = false;
            {
                std::lock_guard<std::mutex> lock(sessions_mutex_);
                allow = sessions_.size() < config_.max_clients;
            }
            if (!allow) {
                auto sock_ptr = std::make_shared<asio::ip::tcp::socket>(std::move(socket));
                auto resp = std::make_shared<std::string>(
                    BuildHttpErrorResponse(503, "Maximum concurrent automation clients reached."));
                asio::async_write(
                    *sock_ptr,
                    asio::buffer(*resp),
                    [sock_ptr, resp](const asio::error_code&, std::size_t) {
                        asio::error_code close_ec;
                        sock_ptr->close(close_ec);
                    });
            } else {
                auto session = std::make_shared<ClientSession>(
                    *this,
                    std::move(socket),
                    config_.secret,
                    config_.auth_timeout_ms);
                RegisterSession(session);
                session->Start();
            }
        }
        if (running_.load(std::memory_order_acquire)) {
            DoAccept();
        }
    });
}

} // namespace cohavora::automation
