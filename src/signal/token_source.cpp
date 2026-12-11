// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "signal/token_source.h"
#include "signal/websocket_client.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <limits>
#include <system_error>

namespace livekit {

namespace {

bool DecodeBase64Url(std::string_view input, std::string& out) {
    out.clear();
    if (input.empty()) return false;

    std::uint32_t val = 0;
    int valb = -8;
    for (unsigned char c : input) {
        if (c == '=') break;
        int d = -1;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '-' || c == '+') d = 62;
        else if (c == '_' || c == '/') d = 63;
        else return false;

        val = (val << 6) + static_cast<std::uint32_t>(d);
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<char>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return !out.empty();
}

std::string CanonicalOptionsKey(const TokenRequestOptions& options) {
    return BuildTokenRequestJson(options);
}

class FixedTokenSourceAdapter final : public IConfigurableTokenSource {
public:
    explicit FixedTokenSourceAdapter(std::shared_ptr<ITokenSource> inner)
        : inner_(std::move(inner)) {}

    asio::awaitable<TokenSourceResult> Fetch(const TokenRequestOptions&) override {
        if (!inner_) {
            co_return TokenSourceResult{
                std::nullopt,
                TokenSourceError{TokenSourceErrorCode::InvalidArgument, 0, "null token source"}};
        }
        co_return co_await inner_->Fetch();
    }

    void Cancel() noexcept override {
        if (inner_) {
            inner_->Cancel();
        }
    }

private:
    std::shared_ptr<ITokenSource> inner_;
};

bool ParseJsonUint32(const nlohmann::json& val, std::uint32_t& out) noexcept {
    if (val.is_number_unsigned()) {
        const auto u = val.get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>((std::numeric_limits<std::uint32_t>::max)())) {
            return false;
        }
        out = static_cast<std::uint32_t>(u);
        return true;
    }
    if (val.is_number_integer()) {
        const auto s = val.get<std::int64_t>();
        if (s < 0 ||
            static_cast<std::uint64_t>(s) >
                static_cast<std::uint64_t>((std::numeric_limits<std::uint32_t>::max)())) {
            return false;
        }
        out = static_cast<std::uint32_t>(s);
        return true;
    }
    return false;
}

bool ParseRoomConfigurationJson(const nlohmann::json& rc_json, RoomConfiguration& out_cfg) {
    if (!rc_json.is_object()) {
        return false;
    }
    RoomConfiguration cfg;
    if (auto it = rc_json.find("name"); it != rc_json.end()) {
        if (!it->is_string()) return false;
        cfg.name = it->get<std::string>();
    }
    auto pick_opt_u32 = [&](std::string_view snake,
                            std::string_view camel,
                            std::optional<std::uint32_t>& dst) -> bool {
        const auto it_camel = rc_json.find(camel);
        const auto it_snake = rc_json.find(snake);
        if (it_camel != rc_json.end()) {
            std::uint32_t v = 0;
            if (!ParseJsonUint32(*it_camel, v)) return false;
            dst = v;
        }
        if (it_snake != rc_json.end()) {
            std::uint32_t v = 0;
            if (!ParseJsonUint32(*it_snake, v)) return false;
            dst = v;
        }
        return true;
    };
    if (!pick_opt_u32("empty_timeout", "emptyTimeout", cfg.empty_timeout) ||
        !pick_opt_u32("departure_timeout", "departureTimeout", cfg.departure_timeout) ||
        !pick_opt_u32("max_participants", "maxParticipants", cfg.max_participants)) {
        return false;
    }
    if (auto it = rc_json.find("metadata"); it != rc_json.end()) {
        if (!it->is_string()) return false;
        cfg.metadata = it->get<std::string>();
    }
    if (auto it = rc_json.find("agents"); it != rc_json.end()) {
        if (!it->is_array()) return false;
        cfg.agents.reserve(it->size());
        for (const auto& item : *it) {
            if (!item.is_object()) return false;
            RoomAgentDispatch dispatch;
            const auto it_agent_camel = item.find("agentName");
            const auto it_agent_snake = item.find("agent_name");
            if (it_agent_camel != item.end()) {
                if (!it_agent_camel->is_string()) return false;
                dispatch.agent_name = it_agent_camel->get<std::string>();
            }
            if (it_agent_snake != item.end()) {
                if (!it_agent_snake->is_string()) return false;
                dispatch.agent_name = it_agent_snake->get<std::string>();
            }
            if (auto it_meta = item.find("metadata"); it_meta != item.end()) {
                if (!it_meta->is_string()) return false;
                dispatch.metadata = it_meta->get<std::string>();
            }
            cfg.agents.push_back(std::move(dispatch));
        }
    }
    out_cfg = std::move(cfg);
    return true;
}

std::string MapNetworkError(const std::system_error& e) {
    if (e.code() == std::make_error_code(std::errc::timed_out)) {
        return "token request timed out";
    }
    if (e.code() == std::make_error_code(std::errc::invalid_argument)) {
        return "invalid token request configuration";
    }
    if (e.code() == std::make_error_code(std::errc::message_size)) {
        return "token endpoint response exceeded size limit";
    }
    return "token endpoint request failed";
}

} // namespace

std::string BuildTokenRequestJson(const TokenRequestOptions& options) {
    nlohmann::json root = nlohmann::json::object();
    if (options.room_name.has_value()) {
        root["room_name"] = *options.room_name;
    }
    if (options.participant_name.has_value()) {
        root["participant_name"] = *options.participant_name;
    }
    if (options.participant_identity.has_value()) {
        root["participant_identity"] = *options.participant_identity;
    }
    if (options.participant_metadata.has_value()) {
        root["participant_metadata"] = *options.participant_metadata;
    }
    if (!options.participant_attributes.empty()) {
        nlohmann::json attrs = nlohmann::json::object();
        for (const auto& [k, v] : options.participant_attributes) {
            attrs[k] = v;
        }
        root["participant_attributes"] = std::move(attrs);
    }
    if (options.room_config.has_value()) {
        const auto& cfg = *options.room_config;
        nlohmann::json rc = nlohmann::json::object();
        if (!cfg.name.empty()) rc["name"] = cfg.name;
        if (cfg.empty_timeout.has_value()) rc["empty_timeout"] = *cfg.empty_timeout;
        if (cfg.departure_timeout.has_value()) rc["departure_timeout"] = *cfg.departure_timeout;
        if (cfg.max_participants.has_value()) rc["max_participants"] = *cfg.max_participants;
        if (!cfg.metadata.empty()) rc["metadata"] = cfg.metadata;
        if (!cfg.agents.empty()) {
            nlohmann::json agents = nlohmann::json::array();
            for (const auto& agent : cfg.agents) {
                nlohmann::json item = nlohmann::json::object();
                if (!agent.agent_name.empty()) item["agent_name"] = agent.agent_name;
                if (!agent.metadata.empty()) item["metadata"] = agent.metadata;
                agents.push_back(std::move(item));
            }
            rc["agents"] = std::move(agents);
        }
        root["room_config"] = std::move(rc);
    }
    return root.dump();
}

bool ParseTokenRequestOptionsJson(
    std::string_view raw_json,
    TokenRequestOptions& out) noexcept {
    try {
        if (raw_json.empty()) {
            out = TokenRequestOptions{};
            return true;
        }
        const auto j = nlohmann::json::parse(raw_json.begin(), raw_json.end(), nullptr, false);
        if (j.is_discarded() || !j.is_object()) {
            return false;
        }

        TokenRequestOptions parsed;
        auto pick_opt_string = [&](std::string_view snake,
                                   std::string_view camel,
                                   std::optional<std::string>& dst) -> bool {
            const auto it_camel = j.find(camel);
            const auto it_snake = j.find(snake);
            if (it_camel != j.end()) {
                if (!it_camel->is_string()) return false;
                dst = it_camel->get<std::string>();
            }
            if (it_snake != j.end()) {
                if (!it_snake->is_string()) return false;
                dst = it_snake->get<std::string>();
            }
            return true;
        };

        if (!pick_opt_string("room_name", "roomName", parsed.room_name) ||
            !pick_opt_string("participant_name", "participantName", parsed.participant_name) ||
            !pick_opt_string("participant_identity", "participantIdentity", parsed.participant_identity) ||
            !pick_opt_string("participant_metadata", "participantMetadata", parsed.participant_metadata)) {
            return false;
        }

        auto parse_attrs = [&](std::string_view key) -> bool {
            const auto it = j.find(key);
            if (it == j.end()) return true;
            if (!it->is_object()) return false;
            for (auto attr = it->begin(); attr != it->end(); ++attr) {
                if (!attr.value().is_string()) return false;
                parsed.participant_attributes[attr.key()] = attr.value().get<std::string>();
            }
            return true;
        };
        if (!parse_attrs("participantAttributes") || !parse_attrs("participant_attributes")) {
            return false;
        }

        const auto it_rc_camel = j.find("roomConfig");
        const auto it_rc_snake = j.find("room_config");
        if (it_rc_camel != j.end()) {
            RoomConfiguration cfg;
            if (!ParseRoomConfigurationJson(*it_rc_camel, cfg)) return false;
            parsed.room_config = std::move(cfg);
        }
        if (it_rc_snake != j.end()) {
            RoomConfiguration cfg;
            if (!ParseRoomConfigurationJson(*it_rc_snake, cfg)) return false;
            parsed.room_config = std::move(cfg);
        }

        out = std::move(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

TokenSourceResult ParseTokenResponseJson(std::string_view json_body) noexcept {
    try {
        const auto parsed = nlohmann::json::parse(json_body.begin(), json_body.end());
        if (!parsed.is_object()) {
            return {std::nullopt,
                    TokenSourceError{
                        TokenSourceErrorCode::InvalidResponse,
                        0,
                        "token response must be a JSON object"}};
        }
        auto find_string = [&](std::string_view snake, std::string_view camel) -> std::optional<std::string> {
            if (auto it = parsed.find(snake); it != parsed.end() && it->is_string()) {
                return it->get<std::string>();
            }
            if (auto it = parsed.find(camel); it != parsed.end() && it->is_string()) {
                return it->get<std::string>();
            }
            return std::nullopt;
        };

        auto server_url = find_string("server_url", "serverUrl");
        auto token = find_string("participant_token", "participantToken");
        if (!server_url || server_url->empty() || !token || token->empty()) {
            return {std::nullopt,
                    TokenSourceError{
                        TokenSourceErrorCode::InvalidResponse,
                        0,
                        "token response missing required server_url or participant_token"}};
        }
        TokenSourceResponse resp;
        resp.server_url = std::move(*server_url);
        resp.participant_token = std::move(*token);
        resp.participant_name = find_string("participant_name", "participantName");
        resp.room_name = find_string("room_name", "roomName");
        return {std::move(resp), TokenSourceError{}};
    } catch (...) {
        return {std::nullopt,
                TokenSourceError{
                    TokenSourceErrorCode::InvalidResponse,
                    0,
                    "failed to parse token JSON response"}};
    }
}

std::optional<std::chrono::system_clock::time_point> ParseJwtExpiry(
    std::string_view jwt) noexcept {
    const auto dot1 = jwt.find('.');
    if (dot1 == std::string_view::npos) return std::nullopt;
    const auto dot2 = jwt.find('.', dot1 + 1);
    if (dot2 == std::string_view::npos) return std::nullopt;
    const auto payload_b64 = jwt.substr(dot1 + 1, dot2 - dot1 - 1);
    std::string payload_json;
    if (!DecodeBase64Url(payload_b64, payload_json)) {
        return std::nullopt;
    }
    try {
        const auto obj = nlohmann::json::parse(payload_json);
        if (!obj.is_object()) return std::nullopt;
        const auto it = obj.find("exp");
        if (it == obj.end() || (!it->is_number_integer() && !it->is_number_unsigned())) {
            return std::nullopt;
        }
        const auto exp_sec = it->get<std::int64_t>();
        return std::chrono::system_clock::time_point(std::chrono::seconds(exp_sec));
    } catch (...) {
        return std::nullopt;
    }
}

LiteralTokenSource::LiteralTokenSource(std::string server_url, std::string participant_token)
    : server_url_(std::move(server_url))
    , participant_token_(std::move(participant_token)) {}

asio::awaitable<TokenSourceResult> LiteralTokenSource::Fetch() {
    if (server_url_.empty() || participant_token_.empty()) {
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::InvalidArgument,
                0,
                "literal token source requires non-empty url and token"}};
    }
    co_return TokenSourceResult{
        TokenSourceResponse{server_url_, participant_token_, std::nullopt, std::nullopt},
        TokenSourceError{}};
}

CustomTokenSource::CustomTokenSource(Callback callback)
    : callback_(std::move(callback)) {}

void CustomTokenSource::Cancel() noexcept {
    cancelled_.store(true, std::memory_order_release);
}

asio::awaitable<TokenSourceResult> CustomTokenSource::Fetch(
    const TokenRequestOptions& options) {
    const auto make_cancelled = []() {
        return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::Cancelled,
                0,
                "token request cancelled"}};
    };
    if (cancelled_.load(std::memory_order_acquire) ||
        (co_await asio::this_coro::cancellation_state).cancelled() !=
            asio::cancellation_type::none) {
        co_return make_cancelled();
    }
    if (!callback_) {
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::InvalidArgument,
                0,
                "custom token source callback is not set"}};
    }
    try {
        auto res = co_await callback_(options);
        if (cancelled_.load(std::memory_order_acquire)) {
            co_return make_cancelled();
        }
        co_return res;
    } catch (const std::system_error& e) {
        if (cancelled_.load(std::memory_order_acquire) ||
            e.code() == asio::error::operation_aborted ||
            e.code() == std::make_error_code(std::errc::operation_canceled)) {
            co_return make_cancelled();
        }
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::NetworkError,
                0,
                "custom token source threw an exception"}};
    } catch (...) {
        if (cancelled_.load(std::memory_order_acquire)) {
            co_return make_cancelled();
        }
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::NetworkError,
                0,
                "custom token source threw an exception"}};
    }
}

struct EndpointTokenSource::CancelState {
    struct ActiveRequest {
        explicit ActiveRequest(asio::any_io_executor ex)
            : strand(std::move(ex)) {}

        asio::any_io_executor strand;
        asio::cancellation_signal signal;
        bool active = true;
    };

    std::mutex mu;
    bool cancelled = false;
    std::vector<std::weak_ptr<ActiveRequest>> active;

    bool IsCancelled() noexcept {
        std::lock_guard lock(mu);
        return cancelled;
    }

    void CancelAll() noexcept {
        std::vector<std::weak_ptr<ActiveRequest>> snapshot;
        {
            std::lock_guard lock(mu);
            cancelled = true;
            snapshot.swap(active);
        }
        for (const auto& weak_req : snapshot) {
            if (auto req = weak_req.lock()) {
                try {
                    asio::post(req->strand, [req]() {
                        if (req->active) {
                            req->signal.emit(asio::cancellation_type::all);
                        }
                    });
                } catch (...) {
                }
            }
        }
    }
};

EndpointTokenSource::EndpointTokenSource(
    TokenEndpointOptions options,
    asio::ssl::context* external_ssl_context)
    : options_(std::move(options))
    , cancel_state_(std::make_shared<CancelState>()) {
    if (external_ssl_context) {
        ssl_context_ = external_ssl_context;
    } else {
        owned_ssl_context_ = std::make_shared<asio::ssl::context>(
            asio::ssl::context::tls_client);
        EnsureSystemCertificatesLoaded(*owned_ssl_context_);
        ssl_context_ = owned_ssl_context_.get();
    }
}

EndpointTokenSource::~EndpointTokenSource() = default;

void EndpointTokenSource::Cancel() noexcept {
    if (cancel_state_) {
        cancel_state_->CancelAll();
    }
}

asio::awaitable<TokenSourceResult> EndpointTokenSource::Fetch(
    const TokenRequestOptions& options) {
    const auto make_cancelled = []() {
        return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::Cancelled,
                0,
                "token request cancelled"}};
    };

    auto cancel_state = cancel_state_;
    if (!cancel_state || cancel_state->IsCancelled() ||
        (co_await asio::this_coro::cancellation_state).cancelled() !=
            asio::cancellation_type::none) {
        co_return make_cancelled();
    }

    if (options_.url.empty()) {
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::InvalidUrl,
                0,
                "endpoint URL is empty"}};
    }

    std::error_code admission_ec;
    auto admitted = AdmitCredentialUrl(
        options_.url, CredentialUrlKind::Http, options_.url_policy, admission_ec);
    if (!admitted) {
        const bool is_policy_block =
            admission_ec == std::make_error_code(std::errc::permission_denied) ||
            admission_ec == std::make_error_code(std::errc::protocol_not_supported);
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                is_policy_block ? TokenSourceErrorCode::PolicyRejected
                                : TokenSourceErrorCode::InvalidUrl,
                0,
                is_policy_block ? "endpoint URL rejected by transport security policy"
                                : "invalid token endpoint URL"}};
    }

    HttpRequestOptions req;
    req.method = options_.method.empty() ? "POST" : options_.method;
    req.headers = options_.headers;
    auto has_header = [&](std::string_view name) {
        return std::any_of(req.headers.begin(), req.headers.end(), [&](const auto& kv) {
            if (kv.first.size() != name.size()) return false;
            for (std::size_t i = 0; i < name.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(kv.first[i])) !=
                    std::tolower(static_cast<unsigned char>(name[i]))) {
                    return false;
                }
            }
            return true;
        });
    };
    if (!has_header("content-type")) {
        req.headers.emplace_back("Content-Type", "application/json");
    }
    if (!has_header("accept")) {
        req.headers.emplace_back("Accept", "application/json");
    }
    req.body = BuildTokenRequestJson(options);
    req.timeout = options_.timeout;
    req.policy = options_.url_policy;

    const auto exec = co_await asio::this_coro::executor;
    auto strand = asio::make_strand(exec);
    auto ssl_keepalive = owned_ssl_context_;
    asio::ssl::context* ssl_ctx = ssl_context_;
    const std::string url = options_.url;

    HttpResponse res;
    try {
        res = co_await asio::co_spawn(
            strand,
            [strand, cancel_state, ssl_keepalive, ssl_ctx, url, req = std::move(req)]() mutable
                -> asio::awaitable<HttpResponse> {
                auto slot_owner = std::make_shared<CancelState::ActiveRequest>(strand);
                {
                    std::lock_guard lock(cancel_state->mu);
                    if (cancel_state->cancelled) {
                        throw std::system_error(asio::error::operation_aborted);
                    }
                    cancel_state->active.push_back(slot_owner);
                }

                auto parent_cs = co_await asio::this_coro::cancellation_state;
                if (parent_cs.cancelled() != asio::cancellation_type::none) {
                    slot_owner->active = false;
                    throw std::system_error(asio::error::operation_aborted);
                }
                if (parent_cs.slot().is_connected()) {
                    parent_cs.slot().assign(
                        [weak_slot = std::weak_ptr<CancelState::ActiveRequest>(slot_owner)](
                            asio::cancellation_type_t type) {
                            if (type != asio::cancellation_type::none) {
                                if (auto s = weak_slot.lock(); s && s->active) {
                                    s->signal.emit(type);
                                }
                            }
                        });
                }

                struct UnregisterGuard {
                    std::shared_ptr<CancelState> state;
                    std::shared_ptr<CancelState::ActiveRequest> owner;
                    asio::cancellation_slot parent_slot;
                    ~UnregisterGuard() {
                        if (parent_slot.is_connected()) {
                            parent_slot.clear();
                        }
                        owner->active = false;
                        std::lock_guard lock(state->mu);
                        auto& vec = state->active;
                        vec.erase(
                            std::remove_if(
                                vec.begin(),
                                vec.end(),
                                [&](const std::weak_ptr<CancelState::ActiveRequest>& w) {
                                    auto sp = w.lock();
                                    return !sp || sp == owner;
                                }),
                            vec.end());
                    }
                } guard{cancel_state, slot_owner, parent_cs.slot()};

                co_return co_await asio::co_spawn(
                    strand,
                    HttpClient::Request(*ssl_ctx, url, std::move(req)),
                    asio::bind_cancellation_slot(
                        slot_owner->signal.slot(), asio::use_awaitable));
            },
            asio::use_awaitable);
    } catch (const std::system_error& e) {
        if (cancel_state->IsCancelled() ||
            e.code() == asio::error::operation_aborted ||
            e.code() == std::make_error_code(std::errc::operation_canceled)) {
            co_return make_cancelled();
        }
        const auto code = e.code() == std::make_error_code(std::errc::timed_out)
            ? TokenSourceErrorCode::Timeout
            : (e.code() == std::make_error_code(std::errc::invalid_argument)
                   ? TokenSourceErrorCode::InvalidArgument
                   : TokenSourceErrorCode::NetworkError);
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{code, 0, MapNetworkError(e)}};
    } catch (...) {
        if (cancel_state->IsCancelled()) {
            co_return make_cancelled();
        }
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::NetworkError,
                0,
                "token endpoint request failed"}};
    }

    if (cancel_state->IsCancelled()) {
        co_return make_cancelled();
    }

    if (res.status_code < 200 || res.status_code >= 300) {
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::HttpStatusError,
                res.status_code,
                "token endpoint returned HTTP " + std::to_string(res.status_code)}};
    }

    if (res.transfer_encoding_chunked) {
        std::string decoded_body;
        if (!DecodeHttpChunkedBody(res.body, decoded_body, HttpClient::kMaxBodyBytes)) {
            co_return TokenSourceResult{
                std::nullopt,
                TokenSourceError{
                    TokenSourceErrorCode::InvalidResponse,
                    res.status_code,
                    "invalid chunked encoding in token response"}};
        }
        res.body = std::move(decoded_body);
    }

    co_return ParseTokenResponseJson(res.body);
}

void CachingTokenSource::WaiterSlot::Notify() noexcept {
    std::function<void()> cb;
    {
        std::lock_guard lock(mu);
        if (ready) {
            return;
        }
        ready = true;
        cb = std::move(on_ready);
    }
    if (cb) {
        try {
            cb();
        } catch (...) {
        }
    }
}

asio::awaitable<void> CachingTokenSource::AwaitWaiterSlot(
    std::shared_ptr<WaiterSlot> slot,
    asio::any_io_executor exec) {
    co_await asio::async_initiate<decltype(asio::use_awaitable), void()>(
        [slot = std::move(slot), exec = std::move(exec)](auto handler) mutable {
            using Handler = decltype(handler);
            auto cslot = asio::get_associated_cancellation_slot(handler);
            struct Holder {
                asio::any_io_executor executor;
                std::optional<Handler> handler;

                Holder(asio::any_io_executor ex, Handler&& h)
                    : executor(std::move(ex))
                    , handler(std::move(h)) {}
            };
            auto holder = std::make_shared<Holder>(exec, std::move(handler));
            auto schedule = [holder]() {
                asio::post(holder->executor, [holder]() {
                    if (holder->handler.has_value()) {
                        Handler h = std::move(*holder->handler);
                        holder->handler.reset();
                        h();
                    }
                });
            };

            if (cslot.is_connected()) {
                cslot.assign([weak_slot = std::weak_ptr<WaiterSlot>(slot)](
                                 asio::cancellation_type_t type) {
                    if (type != asio::cancellation_type::none) {
                        if (auto s = weak_slot.lock()) {
                            s->Notify();
                        }
                    }
                });
            }

            bool immediate = false;
            {
                std::lock_guard lock(slot->mu);
                if (slot->ready) {
                    immediate = true;
                } else {
                    slot->on_ready = schedule;
                }
            }
            if (immediate) {
                schedule();
            }
        },
        asio::use_awaitable);
}

CachingTokenSource::CachingTokenSource(
    std::shared_ptr<IConfigurableTokenSource> inner,
    std::chrono::seconds refresh_margin,
    ClockFn now_fn)
    : inner_(std::move(inner))
    , refresh_margin_(refresh_margin.count() < 0 ? std::chrono::seconds::zero() : refresh_margin)
    , now_fn_(now_fn ? std::move(now_fn) : []() { return std::chrono::system_clock::now(); })
    , state_(std::make_shared<SharedState>()) {}

CachingTokenSource::CachingTokenSource(
    std::shared_ptr<ITokenSource> inner,
    std::chrono::seconds refresh_margin,
    ClockFn now_fn)
    : inner_(inner ? std::static_pointer_cast<IConfigurableTokenSource>(
                         std::make_shared<FixedTokenSourceAdapter>(std::move(inner)))
                   : nullptr)
    , refresh_margin_(refresh_margin.count() < 0 ? std::chrono::seconds::zero() : refresh_margin)
    , now_fn_(now_fn ? std::move(now_fn) : []() { return std::chrono::system_clock::now(); })
    , state_(std::make_shared<SharedState>()) {}

CachingTokenSource::~CachingTokenSource() = default;

void CachingTokenSource::Invalidate() noexcept {
    if (!state_) return;
    std::lock_guard lock(state_->mutex);
    state_->cached.reset();
    ++state_->cache_epoch;
}

void CachingTokenSource::Cancel() noexcept {
    std::vector<std::shared_ptr<WaiterSlot>> to_wake;
    if (state_) {
        std::lock_guard lock(state_->mutex);
        state_->cancelled = true;
        state_->cached.reset();
        ++state_->cache_epoch;
        to_wake.swap(state_->waiters);
    }
    for (const auto& w : to_wake) {
        if (w) {
            w->Notify();
        }
    }
    if (inner_) {
        inner_->Cancel();
    }
}

asio::awaitable<TokenSourceResult> CachingTokenSource::Fetch(
    const TokenRequestOptions& options) {
    const auto make_cancelled = []() {
        return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::Cancelled,
                0,
                "token fetch cancelled"}};
    };

    if (!inner_ || !state_) {
        co_return TokenSourceResult{
            std::nullopt,
            TokenSourceError{
                TokenSourceErrorCode::InvalidArgument,
                0,
                "caching token source has null inner source"}};
    }

    const std::string options_key = CanonicalOptionsKey(options);
    const auto exec = co_await asio::this_coro::executor;
    auto shared = state_;
    auto inner = inner_;
    const auto refresh_margin = refresh_margin_;
    const auto now_fn = now_fn_;

    for (;;) {
        if ((co_await asio::this_coro::cancellation_state).cancelled() !=
            asio::cancellation_type::none) {
            co_return make_cancelled();
        }

        std::shared_ptr<WaiterSlot> waiter;
        std::shared_ptr<InFlightResult> joined_result;
        bool same_key_waiter = false;
        std::uint64_t leader_epoch = 0;
        std::shared_ptr<InFlightResult> leader_state;

        {
            std::lock_guard lock(shared->mutex);
            if (shared->cancelled) {
                co_return make_cancelled();
            }

            const auto now_tp = now_fn();
            if (shared->cached.has_value() && shared->cached->options_key == options_key) {
                const bool fresh = !shared->cached->expiry.has_value() ||
                    (now_tp + refresh_margin < *shared->cached->expiry);
                if (fresh) {
                    co_return TokenSourceResult{shared->cached->response, TokenSourceError{}};
                }
            }

            if (shared->fetch_in_flight) {
                waiter = std::make_shared<WaiterSlot>();
                shared->waiters.push_back(waiter);
                if (shared->in_flight_key == options_key &&
                    shared->in_flight_epoch == shared->cache_epoch) {
                    joined_result = shared->in_flight_result;
                    same_key_waiter = true;
                }
            } else {
                shared->fetch_in_flight = true;
                shared->in_flight_key = options_key;
                shared->in_flight_epoch = shared->cache_epoch;
                shared->in_flight_result = std::make_shared<InFlightResult>();
                leader_state = shared->in_flight_result;
                leader_epoch = shared->cache_epoch;
            }
        }

        if (waiter) {
            co_await AwaitWaiterSlot(waiter, exec);
            if ((co_await asio::this_coro::cancellation_state).cancelled() !=
                asio::cancellation_type::none) {
                co_return make_cancelled();
            }
            std::optional<TokenSourceResult> ready_result;
            {
                std::lock_guard lock(shared->mutex);
                if (shared->cancelled) {
                    co_return make_cancelled();
                }
                if (same_key_waiter && joined_result && joined_result->completed) {
                    ready_result = joined_result->result;
                }
            }
            if (ready_result.has_value()) {
                co_return std::move(*ready_result);
            }
            continue;
        }

        // Leader coroutine runs inner->Fetch(options) outside shared->mutex.
        bool finished_cleanly = false;
        struct LeaderGuard {
            std::shared_ptr<SharedState> shared;
            std::shared_ptr<InFlightResult> state;
            bool* finished;
            ~LeaderGuard() {
                if (*finished || !shared) return;
                std::vector<std::shared_ptr<WaiterSlot>> to_wake;
                {
                    std::lock_guard lock(shared->mutex);
                    if (state && !state->completed) {
                        state->completed = true;
                        state->result = TokenSourceResult{
                            std::nullopt,
                            TokenSourceError{
                                TokenSourceErrorCode::Cancelled,
                                0,
                                "in-flight token fetch aborted"}};
                    }
                    shared->fetch_in_flight = false;
                    shared->in_flight_key.clear();
                    shared->in_flight_epoch = 0;
                    shared->in_flight_result.reset();
                    to_wake.swap(shared->waiters);
                }
                for (const auto& w : to_wake) {
                    if (w) {
                        w->Notify();
                    }
                }
            }
        } guard{shared, leader_state, &finished_cleanly};

        TokenSourceResult result;
        try {
            result = co_await inner->Fetch(options);
        } catch (const std::system_error& e) {
            if (e.code() == asio::error::operation_aborted ||
                e.code() == std::make_error_code(std::errc::operation_canceled)) {
                result = make_cancelled();
            } else {
                result = TokenSourceResult{
                    std::nullopt,
                    TokenSourceError{
                        TokenSourceErrorCode::NetworkError,
                        0,
                        "inner token source failed"}};
            }
        } catch (...) {
            result = TokenSourceResult{
                std::nullopt,
                TokenSourceError{
                    TokenSourceErrorCode::NetworkError,
                    0,
                    "inner token source failed"}};
        }

        std::vector<std::shared_ptr<WaiterSlot>> to_wake;
        {
            std::lock_guard lock(shared->mutex);
            if (shared->cancelled) {
                result = make_cancelled();
            } else if (result.ok() && shared->cache_epoch == leader_epoch) {
                CachedEntry entry;
                entry.response = *result.response;
                entry.options_key = options_key;
                entry.expiry = ParseJwtExpiry(result.response->participant_token);
                shared->cached = std::move(entry);
            }
            if (leader_state) {
                leader_state->completed = true;
                leader_state->result = result;
            }
            shared->fetch_in_flight = false;
            shared->in_flight_key.clear();
            shared->in_flight_epoch = 0;
            shared->in_flight_result.reset();
            to_wake.swap(shared->waiters);
            finished_cleanly = true;
        }
        for (const auto& w : to_wake) {
            if (w) {
                w->Notify();
            }
        }
        co_return result;
    }
}

} // namespace livekit
