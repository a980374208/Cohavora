// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "signal/region_provider.h"
#include "signal/credential_url.h"

#include <asio.hpp>
#include <asio/ssl.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if !defined(NDEBUG) || defined(COHAVORA_ALLOW_DEV_TOKEN_SOURCE)
#include <openssl/evp.h>
#include <openssl/hmac.h>
#endif

namespace livekit {

struct RoomAgentDispatch {
    std::string agent_name;
    std::string metadata;
    bool operator==(const RoomAgentDispatch&) const = default;
};

struct RoomConfiguration {
    std::string name;
    std::optional<std::uint32_t> empty_timeout;
    std::optional<std::uint32_t> departure_timeout;
    std::optional<std::uint32_t> max_participants;
    std::string metadata;
    std::vector<RoomAgentDispatch> agents;
    bool operator==(const RoomConfiguration&) const = default;
};

struct TokenRequestOptions {
    std::optional<std::string> room_name;
    std::optional<std::string> participant_name;
    std::optional<std::string> participant_identity;
    std::optional<std::string> participant_metadata;
    std::map<std::string, std::string> participant_attributes;
    std::optional<RoomConfiguration> room_config;
    bool operator==(const TokenRequestOptions&) const = default;
};

struct TokenSourceResponse {
    std::string server_url;
    std::string participant_token;
    std::optional<std::string> participant_name;
    std::optional<std::string> room_name;
    bool operator==(const TokenSourceResponse&) const = default;
};

enum class TokenSourceErrorCode {
    Ok = 0,
    InvalidArgument,
    InvalidUrl,
    PolicyRejected,
    NetworkError,
    Timeout,
    HttpStatusError,
    InvalidResponse,
    Cancelled,
};

struct TokenSourceError {
    TokenSourceErrorCode code = TokenSourceErrorCode::Ok;
    int http_status = 0;
    /// Sanitized diagnostic summary: never contains raw tokens, secrets, or headers.
    std::string safe_message;
};

struct TokenSourceResult {
    std::optional<TokenSourceResponse> response;
    TokenSourceError error{};

    bool ok() const noexcept {
        return response.has_value() && error.code == TokenSourceErrorCode::Ok;
    }
};

struct TokenEndpointOptions {
    std::string url;
    std::string method = "POST";
    std::vector<std::pair<std::string, std::string>> headers;
    std::chrono::milliseconds timeout{5000};
    /// Defaults to fail-closed HTTPS; opt in explicitly for plaintext loopback tests.
    CredentialUrlPolicy url_policy{};
};

/// Serializes TokenRequestOptions to LiveKit's standard JSON request schema.
std::string BuildTokenRequestJson(const TokenRequestOptions& options);

/// Parses LiveKit token request options JSON (supports snake_case and camelCase, including room_config).
bool ParseTokenRequestOptionsJson(
    std::string_view raw_json,
    TokenRequestOptions& out) noexcept;

/// Parses LiveKit token endpoint JSON (supports snake_case and camelCase).
TokenSourceResult ParseTokenResponseJson(std::string_view json_body) noexcept;

/// Decodes an unverified JWT payload segment in pure C++ and extracts `exp` if valid.
std::optional<std::chrono::system_clock::time_point> ParseJwtExpiry(
    std::string_view jwt) noexcept;

class ITokenSource {
public:
    virtual ~ITokenSource() = default;
    virtual asio::awaitable<TokenSourceResult> Fetch() = 0;
    virtual void Cancel() noexcept {}
};

class IConfigurableTokenSource : public ITokenSource {
public:
    ~IConfigurableTokenSource() override = default;
    asio::awaitable<TokenSourceResult> Fetch() override {
        co_return co_await Fetch(TokenRequestOptions{});
    }
    virtual asio::awaitable<TokenSourceResult> Fetch(
        const TokenRequestOptions& options) = 0;
};

class LiteralTokenSource final : public ITokenSource {
public:
    LiteralTokenSource(std::string server_url, std::string participant_token);

    asio::awaitable<TokenSourceResult> Fetch() override;

private:
    std::string server_url_;
    std::string participant_token_;
};

class CustomTokenSource final : public IConfigurableTokenSource {
public:
    using Callback = std::function<asio::awaitable<TokenSourceResult>(
        const TokenRequestOptions&)>;

    explicit CustomTokenSource(Callback callback);

    asio::awaitable<TokenSourceResult> Fetch(
        const TokenRequestOptions& options) override;

    void Cancel() noexcept override;

private:
    Callback callback_;
    std::atomic<bool> cancelled_{false};
};

class EndpointTokenSource final : public IConfigurableTokenSource {
public:
    explicit EndpointTokenSource(
        TokenEndpointOptions options,
        asio::ssl::context* external_ssl_context = nullptr);

    ~EndpointTokenSource() override;

    asio::awaitable<TokenSourceResult> Fetch(
        const TokenRequestOptions& options) override;

    void Cancel() noexcept override;

private:
    struct CancelState;

    TokenEndpointOptions options_;
    std::shared_ptr<asio::ssl::context> owned_ssl_context_;
    asio::ssl::context* ssl_context_ = nullptr;
    std::shared_ptr<CancelState> cancel_state_;
};

/// Thread-safe, coroutine-friendly single-flight token cache with pre-expiry refresh.
class CachingTokenSource final : public IConfigurableTokenSource {
public:
    using ClockFn = std::function<std::chrono::system_clock::time_point()>;

    static constexpr std::chrono::seconds kDefaultRefreshMargin{60};

    explicit CachingTokenSource(
        std::shared_ptr<IConfigurableTokenSource> inner,
        std::chrono::seconds refresh_margin = kDefaultRefreshMargin,
        ClockFn now_fn = {});

    explicit CachingTokenSource(
        std::shared_ptr<ITokenSource> inner,
        std::chrono::seconds refresh_margin = kDefaultRefreshMargin,
        ClockFn now_fn = {});

    ~CachingTokenSource() override;

    asio::awaitable<TokenSourceResult> Fetch(
        const TokenRequestOptions& options) override;

    void Invalidate() noexcept;
    void Cancel() noexcept override;

private:
    struct CachedEntry {
        TokenSourceResponse response;
        std::string options_key;
        std::optional<std::chrono::system_clock::time_point> expiry;
    };

    struct InFlightResult {
        bool completed = false;
        TokenSourceResult result;
    };

    struct WaiterSlot {
        std::mutex mu;
        bool ready = false;
        std::function<void()> on_ready;

        void Notify() noexcept;
    };

    struct SharedState {
        std::mutex mutex;
        bool cancelled = false;
        std::uint64_t cache_epoch = 0;
        std::optional<CachedEntry> cached;
        bool fetch_in_flight = false;
        std::string in_flight_key;
        std::uint64_t in_flight_epoch = 0;
        std::shared_ptr<InFlightResult> in_flight_result;
        std::vector<std::shared_ptr<WaiterSlot>> waiters;
    };

    static asio::awaitable<void> AwaitWaiterSlot(
        std::shared_ptr<WaiterSlot> slot,
        asio::any_io_executor exec);

    std::shared_ptr<IConfigurableTokenSource> inner_;
    std::chrono::seconds refresh_margin_;
    ClockFn now_fn_;
    std::shared_ptr<SharedState> state_;
};

#if !defined(NDEBUG) || defined(COHAVORA_ALLOW_DEV_TOKEN_SOURCE)
/// Local HS256 JWT minting helper for Debug builds & explicit test suites only.
/// Excluded from Release / RelWithDebInfo kernel production binaries.
class DevelopmentTokenSource final : public IConfigurableTokenSource {
public:
    using ClockFn = std::function<std::chrono::system_clock::time_point()>;

    DevelopmentTokenSource(
        std::string server_url,
        std::string api_key,
        std::string api_secret,
        std::chrono::seconds ttl = std::chrono::hours(1),
        ClockFn now_fn = {})
        : server_url_(std::move(server_url))
        , api_key_(std::move(api_key))
        , api_secret_(std::move(api_secret))
        , ttl_(ttl)
        , now_fn_(now_fn ? std::move(now_fn) : []() { return std::chrono::system_clock::now(); }) {}

    asio::awaitable<TokenSourceResult> Fetch(
        const TokenRequestOptions& options) override {
        if (server_url_.empty() || api_key_.empty() || api_secret_.empty() ||
            ttl_ <= std::chrono::seconds::zero()) {
            co_return TokenSourceResult{
                std::nullopt,
                TokenSourceError{
                    TokenSourceErrorCode::InvalidArgument,
                    0,
                    "development token source missing required configuration"}};
        }
        const auto now_tp = now_fn_();
        const auto nbf = std::chrono::duration_cast<std::chrono::seconds>(
            now_tp.time_since_epoch()).count();
        const auto exp = nbf + ttl_.count();

        const std::string header_json = R"({"alg":"HS256","typ":"JWT"})";
        const std::string payload_json = BuildDevPayloadJson(options, nbf, exp);
        const std::string signing_input =
            Base64UrlEncode(header_json) + "." + Base64UrlEncode(payload_json);

        unsigned char digest[EVP_MAX_MD_SIZE]{};
        unsigned int digest_len = 0;
        if (!HMAC(EVP_sha256(),
                  api_secret_.data(),
                  static_cast<int>(api_secret_.size()),
                  reinterpret_cast<const unsigned char*>(signing_input.data()),
                  signing_input.size(),
                  digest,
                  &digest_len) ||
            digest_len == 0) {
            co_return TokenSourceResult{
                std::nullopt,
                TokenSourceError{
                    TokenSourceErrorCode::InvalidArgument,
                    0,
                    "failed to compute HMAC-SHA256 signature"}};
        }

        const std::string signature = Base64UrlEncode(
            std::string_view(reinterpret_cast<const char*>(digest), digest_len));
        TokenSourceResponse resp;
        resp.server_url = server_url_;
        resp.participant_token = signing_input + "." + signature;
        resp.participant_name = options.participant_name;
        resp.room_name = options.room_name;
        co_return TokenSourceResult{std::move(resp), TokenSourceError{}};
    }

    static std::string Base64UrlEncode(std::string_view input) {
        static constexpr char kAlphabet[] =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        std::string out;
        out.reserve(((input.size() + 2) / 3) * 4);
        std::size_t i = 0;
        while (i + 3 <= input.size()) {
            const std::uint32_t triple =
                (static_cast<std::uint32_t>(static_cast<unsigned char>(input[i])) << 16) |
                (static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + 1])) << 8) |
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + 2]));
            out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
            out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
            out.push_back(kAlphabet[(triple >> 6) & 0x3F]);
            out.push_back(kAlphabet[triple & 0x3F]);
            i += 3;
        }
        const std::size_t rem = input.size() - i;
        if (rem == 1) {
            const std::uint32_t val =
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i]));
            out.push_back(kAlphabet[(val >> 2) & 0x3F]);
            out.push_back(kAlphabet[(val << 4) & 0x3F]);
        } else if (rem == 2) {
            const std::uint32_t val =
                (static_cast<std::uint32_t>(static_cast<unsigned char>(input[i])) << 8) |
                static_cast<std::uint32_t>(static_cast<unsigned char>(input[i + 1]));
            out.push_back(kAlphabet[(val >> 10) & 0x3F]);
            out.push_back(kAlphabet[(val >> 4) & 0x3F]);
            out.push_back(kAlphabet[(val << 2) & 0x3F]);
        }
        return out;
    }

private:
    static std::string EscapeJson(std::string_view s) {
        std::string out;
        out.reserve(s.size() + 4);
        for (unsigned char c : s) {
            switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(kHex[(c >> 4) & 0xF]);
                    out.push_back(kHex[c & 0xF]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
            }
        }
        return out;
    }

    std::string BuildDevPayloadJson(
        const TokenRequestOptions& opts,
        std::int64_t nbf,
        std::int64_t exp) const {
        std::string json = "{";
        json += "\"iss\":\"" + EscapeJson(api_key_) + "\"";
        const std::string sub = opts.participant_identity.value_or(
            opts.participant_name.value_or("dev-user"));
        json += ",\"sub\":\"" + EscapeJson(sub) + "\"";
        json += ",\"nbf\":" + std::to_string(nbf);
        json += ",\"exp\":" + std::to_string(exp);
        if (opts.participant_name.has_value()) {
            json += ",\"name\":\"" + EscapeJson(*opts.participant_name) + "\"";
        }
        if (opts.participant_metadata.has_value()) {
            json += ",\"metadata\":\"" + EscapeJson(*opts.participant_metadata) + "\"";
        }
        if (!opts.participant_attributes.empty()) {
            json += ",\"attributes\":{";
            bool first = true;
            for (const auto& [k, v] : opts.participant_attributes) {
                if (!first) json += ",";
                first = false;
                json += "\"" + EscapeJson(k) + "\":\"" + EscapeJson(v) + "\"";
            }
            json += "}";
        }
        json += ",\"video\":{\"roomJoin\":true";
        if (opts.room_name.has_value()) {
            json += ",\"room\":\"" + EscapeJson(*opts.room_name) + "\"";
        }
        json += "}";
        json += "}";
        return json;
    }

    std::string server_url_;
    std::string api_key_;
    std::string api_secret_;
    std::chrono::seconds ttl_;
    ClockFn now_fn_;
};
#endif

} // namespace livekit
