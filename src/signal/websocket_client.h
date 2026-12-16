// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "coro_allocator.h"
#include "credential_url.h"
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <memory>
#include <variant>
#include <mutex>
#include <queue>
#include <optional>
#include <system_error>
#include <cstdint>
#include <atomic>
#include <utility>

namespace livekit {
namespace diagnostic { class SdpSendTrace; }

// WebSocket upgrade failures must retain the HTTP status.  In particular, the
// signaling layer may fall back from /rtc/v1 to /rtc only for a genuine 404;
// collapsing every non-101 response to connection_refused loses that semantic.
std::error_code MakeWebSocketHttpError(unsigned int status_code);
std::optional<unsigned int> WebSocketHttpStatus(const std::error_code& error);
bool IsWebSocketHttpStatus(const std::error_code& error, unsigned int status_code);

// Allocation-free admission of a peer-declared length before conversion to size_t.
std::error_code CheckWebSocketFrameLength(uint64_t payload_length) noexcept;

// Loads OS trust store certificates into ssl_ctx at most once per OpenSSL SSL_CTX*.
void EnsureSystemCertificatesLoaded(asio::ssl::context& ssl_ctx,
    const std::optional<std::function<bool(asio::ssl::context&)>>& policy = std::nullopt);

struct HttpProxyEndpoint {
    std::string host;
    std::string port;
    std::string credentials;
};

// Resolves HTTP(S)_PROXY environment variables while honoring NO_PROXY / no_proxy.
std::optional<std::string> GetHttpProxyEnv(bool is_secure, std::string_view target_host);
std::optional<HttpProxyEndpoint> ParseHttpProxyEndpoint(std::string value);
std::string FormatHttpProxyAuthorizationHeader(std::string_view credentials);

// Decodes an HTTP/1.1 Transfer-Encoding: chunked wire payload into decoded_out.
bool DecodeHttpChunkedBody(std::string_view wire_body,
                           std::string& decoded_out,
                           size_t max_decoded_bytes = 64ULL * 1024 * 1024);

class WebSocketClient : public std::enable_shared_from_this<WebSocketClient> {
public:
    using MessageCallback = std::function<void(const std::vector<uint8_t>& binary_payload)>;
    using TextMessageCallback = std::function<void(const std::string& text_payload)>;
    using CloseCallback = std::function<void(uint16_t code, const std::string& reason)>;
    using ErrorCallback = std::function<void(const std::error_code& ec)>;
    using HeaderList = std::vector<std::pair<std::string, std::string>>;

    WebSocketClient(asio::any_io_executor executor, asio::ssl::context& ssl_ctx);
    WebSocketClient(asio::io_context& io_ctx, asio::ssl::context& ssl_ctx);
    ~WebSocketClient();

    // Connect to WebSocket server, returns awaitable error_code
    asio::awaitable<std::error_code> Connect(std::string url_str, 
                                             std::string token, 
                                             std::chrono::milliseconds timeout,
                                             CredentialUrlPolicy policy = {});
    asio::awaitable<std::error_code> Connect(std::string url_str,
                                             std::string token,
                                             std::chrono::milliseconds timeout,
                                             CredentialUrlPolicy policy,
                                             HeaderList extra_headers);

    // Start background read loop
    void StartRead();

    // Send messages
    asio::awaitable<void> SendBinary(std::vector<uint8_t> data,
        std::shared_ptr<diagnostic::SdpSendTrace> trace = {}, bool wait_for_write = false);
    asio::awaitable<void> SendText(std::string text);
    asio::awaitable<void> SendPing(std::vector<uint8_t> payload = {});

    // Close WebSocket
    asio::awaitable<void> Close(uint16_t code, const std::string& reason);
    // Immediately terminates this transport. Cleanup paths use this when a
    // coroutine can no longer await a graceful close.
    void Abort();

    // Callback replacement is serialized with read/write/shutdown on strand_.
    void SetOnMessage(MessageCallback cb);
    void SetOnTextMessage(TextMessageCallback cb);
    void SetOnClose(CloseCallback cb);
    void SetOnError(ErrorCallback cb);

    bool IsConnected() const { return connected_.load(std::memory_order_acquire); }
    size_t QueuedBytes() const { return queued_bytes_.load(std::memory_order_acquire); }
    std::string LastHandshakeErrorDetail() const;

private:
    friend class RoomConnectAttemptInspectionAccess;
    // Installed on strand_ before observation; reports the actual
    // shutdown boundary without substituting transport operations.
    std::function<void(bool)> before_shutdown_observer_;
    struct QueuedMessage {
        std::shared_ptr<diagnostic::SdpSendTrace> trace;
        std::vector<uint8_t> data;
        std::unique_ptr<asio::steady_timer> completion;
        bool written = false;

        void Finish(bool success) {
            if (!completion) return;
            written = success;
            completion->expires_at(asio::steady_timer::time_point::min());
        }
    };

    asio::awaitable<void> ReadLoop();
    asio::awaitable<void> ReadFrame();
    asio::awaitable<void> HandleFrame(uint8_t opcode, bool fin, std::vector<uint8_t> payload);
    asio::awaitable<std::error_code> ConnectOnOwner(
        std::string url_str,
        std::string token,
        std::chrono::milliseconds timeout,
        CredentialUrlPolicy policy,
        HeaderList extra_headers);
    asio::awaitable<void> CloseOnOwner(uint16_t code, std::string reason);
    void AbortOnOwner();

    asio::awaitable<void> SendRawFrame(uint8_t opcode, const std::vector<uint8_t>& payload,
        std::shared_ptr<diagnostic::SdpSendTrace> trace = {}, bool wait_for_write = false);
    asio::awaitable<void> WriteLoop();
    std::shared_ptr<QueuedMessage> PopWriteQueue();
    void ResetWritingState();

    // Stream operations
    asio::awaitable<void> AsyncConnectSocket(std::string host, std::string port);
    asio::awaitable<void> AsyncHttpProxyConnect(std::string proxy_host, std::string proxy_port, std::string target_host, std::string target_port, std::optional<std::string> auth_header);
    asio::awaitable<void> AsyncSslHandshake(std::string host);
    asio::awaitable<void> AsyncWsHandshake(Url url, std::string token, HeaderList extra_headers);

    // Send and read Helpers
    asio::awaitable<size_t> async_read_stream(asio::mutable_buffer buf);
    asio::awaitable<size_t> async_write_stream(asio::const_buffer buf);

    void shutdown_stream();
    void handle_error(const std::error_code& ec);

private:
    asio::ssl::context& ssl_ctx_;
    asio::strand<asio::any_io_executor> strand_;
    
    // Stream variant
    using SocketPtr = std::unique_ptr<asio::ip::tcp::socket>;
    using SslStreamPtr = std::unique_ptr<asio::ssl::stream<asio::ip::tcp::socket>>;
    std::variant<std::monostate, SocketPtr, SslStreamPtr> stream_;

    bool is_ssl_ = false;
    std::atomic<bool> connected_{false};
    bool closed_by_us_ = false;
    bool abort_started_ = false;

    // Callbacks
    MessageCallback message_cb_;
    TextMessageCallback text_message_cb_;
    CloseCallback close_cb_;
    ErrorCallback error_cb_;

    // Buffer to cache extra bytes read during handshake
    asio::streambuf response_buf_;

    // Fragment reassembly state (strand_-confined)
    static constexpr size_t kMaxAssembledMessageBytes = 8 * 1024 * 1024;
    uint8_t fragment_opcode_ = 0;
    std::vector<uint8_t> fragment_buffer_;

    // Writing states
    std::queue<std::shared_ptr<QueuedMessage>> write_queue_;
    bool writing_ = false;
    std::atomic<size_t> queued_bytes_{0};
    std::mutex write_mutex_;

    mutable std::mutex handshake_diag_mutex_;
    std::string last_handshake_error_detail_;
};

} // namespace livekit
