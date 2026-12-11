// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/sdp_negotiation_trace.h"
#include "signal_client.h"
#include "kernel/kernel_runtime.h"
#include "region_provider.h"
#include "safe_spawn.h"
#include "livekit_rtc.pb.h"
#include "livekit_models.pb.h"
#include "logger/options.pb.h"
#include <sstream>
#include <algorithm>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <zlib.h>

namespace livekit {

namespace {

bool IsRetryableSignalConnectError(const std::error_code& error) {
    if (!error) return false;
    if (WebSocketHttpStatus(error).has_value()) return false;
    if (error == std::make_error_code(std::errc::permission_denied) ||
        error == std::make_error_code(std::errc::invalid_argument) ||
        error == asio::error::operation_aborted) {
        return false;
    }
    if (error.category() == asio::error::get_ssl_category() &&
        ERR_GET_REASON(error.value()) == SSL_R_CERTIFICATE_VERIFY_FAILED) {
        return false;
    }
    return true;
}

struct JoinWaitState {
    std::mutex mutex;
    std::shared_ptr<proto::JoinResponse> response;
    std::vector<std::shared_ptr<proto::SignalResponse>> attempt_events;
    std::string close_reason;
    bool buffer_overflow = false;
};

struct ReconnectWaitState {
    std::mutex mutex;
    std::shared_ptr<proto::ReconnectResponse> response;
    std::vector<std::shared_ptr<proto::SignalResponse>> attempt_events;
    std::string close_reason;
    bool got_leave = false;
    bool buffer_overflow = false;
};

} // namespace

// Base64 helper from websocket_client
static std::string Base64Encode(const unsigned char* buffer, size_t length) {
    static const char char_set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    result.reserve(((length + 2) / 3) * 4);
    size_t i = 0;
    while (i < length) {
        size_t count = length - i;
        uint32_t octet_a = buffer[i++];
        uint32_t octet_b = (count > 1) ? buffer[i++] : 0;
        uint32_t octet_c = (count > 2) ? buffer[i++] : 0;

        uint32_t triple = (octet_a << 16) | (octet_b << 8) | octet_c;

        result.push_back(char_set[(triple >> 18) & 0x3F]);
        result.push_back(char_set[(triple >> 12) & 0x3F]);
        result.push_back((count > 1) ? char_set[(triple >> 6) & 0x3F] : '=');
        result.push_back((count > 2) ? char_set[triple & 0x3F] : '=');
    }
    return result;
}

static std::string UrlEncode(const std::string& value) {
    std::ostringstream escaped;
    escaped.fill('0');
    escaped << std::hex;

    for (char c : value) {
        if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '~') {
            escaped << c;
        } else {
            escaped << '%' << std::setw(2) << std::uppercase << (static_cast<int>(static_cast<unsigned char>(c)) & 0xFF);
        }
    }
    return escaped.str();
}

static std::string Base64UrlEncode(const std::vector<uint8_t>& data) {
    std::string s = Base64Encode(data.data(), data.size());
    for (char& c : s) {
        if (c == '+') c = '-';
        else if (c == '/') c = '_';
    }
    return s;
}

static std::vector<uint8_t> GzipCompress(const std::vector<uint8_t>& data) {
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));

    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        throw std::runtime_error("deflateInit2 failed");
    }

    zs.next_in = const_cast<Bytef*>(data.data());
    zs.avail_in = static_cast<uInt>(data.size());

    int ret;
    std::vector<uint8_t> out;
    out.resize(32768);

    zs.next_out = out.data();
    zs.avail_out = static_cast<uInt>(out.size());

    do {
        if (zs.avail_out == 0) {
            size_t old_size = out.size();
            out.resize(old_size * 2);
            zs.next_out = out.data() + old_size;
            zs.avail_out = static_cast<uInt>(old_size);
        }
        ret = deflate(&zs, Z_FINISH);
    } while (ret == Z_OK);

    if (ret != Z_STREAM_END) {
        deflateEnd(&zs);
        throw std::runtime_error("deflate failed");
    }

    out.resize(zs.total_out);
    deflateEnd(&zs);
    return out;
}

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

static const char* GetLivekitOsName() {
#if defined(_WIN32)
    return "windows";
#elif defined(__ANDROID__)
    return "android";
#elif defined(__OHOS__)
    return "harmonyos";
#elif defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return "ios";
#else
    return "macos";
#endif
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

proto::JoinRequest SignalClient::BuildJoinRequest(
    const SignalOptions& options,
    bool reconnect,
    const std::string& participant_sid,
    const std::optional<std::vector<uint8_t>>& publisher_offer_sdp) {
    livekit::proto::JoinRequest join_req;
    join_req.set_reconnect(reconnect);
    if (!participant_sid.empty()) {
        join_req.set_participant_sid(participant_sid);
    }

    auto* conn_settings = join_req.mutable_connection_settings();
    conn_settings->set_auto_subscribe(options.auto_subscribe);
    conn_settings->set_adaptive_stream(options.adaptive_stream);
    if (options.auto_subscribe_data_track.has_value()) {
        conn_settings->set_auto_subscribe_data_track(*options.auto_subscribe_data_track);
    }

    auto* client_info = join_req.mutable_client_info();
    client_info->set_sdk(livekit::proto::ClientInfo::CPP);
    if (options.sdk_options.sdk_version) {
        client_info->set_version(*options.sdk_options.sdk_version);
    }
    client_info->set_protocol(kLiveKitSignalProtocolVersion);
    client_info->set_client_protocol(1);
    if (options.enable_packet_trailer) {
        client_info->add_capabilities(livekit::proto::ClientInfo::CAP_PACKET_TRAILER);
    }

    const ClientPlatformIdentity platform_identity = GetClientPlatformIdentity();
    client_info->set_os(
        platform_identity.os.empty() ? GetLivekitOsName() : platform_identity.os);
    if (!platform_identity.os_version.empty()) {
        client_info->set_os_version(platform_identity.os_version);
    }
    client_info->set_device_model(
        platform_identity.device_model.empty() ? "PC" : platform_identity.device_model);

    if (publisher_offer_sdp) {
        auto* desc = join_req.mutable_publisher_offer();
        desc->ParseFromArray(publisher_offer_sdp->data(), static_cast<int>(publisher_offer_sdp->size()));
    }
    return join_req;
}

static std::string CreateJoinRequestParam(const SignalOptions& options,
                                          bool reconnect,
                                          const std::string& participant_sid,
                                          const std::optional<std::vector<uint8_t>>& publisher_offer_sdp) {
    const livekit::proto::JoinRequest join_req = SignalClient::BuildJoinRequest(
        options, reconnect, participant_sid, publisher_offer_sdp);

    std::vector<uint8_t> join_bytes(join_req.ByteSizeLong());
    join_req.SerializeToArray(join_bytes.data(), static_cast<int>(join_bytes.size()));

    std::vector<uint8_t> compressed_bytes = join_bytes;
    int compression_type = 0; 
    if (publisher_offer_sdp) {
        try {
            compressed_bytes = GzipCompress(join_bytes);
            compression_type = 1; 
        } catch(...) {
            compression_type = 0;
        }
    }

    livekit::proto::WrappedJoinRequest wrapped;
    wrapped.set_join_request(compressed_bytes.data(), compressed_bytes.size());
    wrapped.set_compression(static_cast<livekit::proto::WrappedJoinRequest_Compression>(compression_type));

    std::vector<uint8_t> wrapped_bytes(wrapped.ByteSizeLong());
    wrapped.SerializeToArray(wrapped_bytes.data(), static_cast<int>(wrapped_bytes.size()));

    return Base64UrlEncode(wrapped_bytes);
}

static std::string GetLivekitUrl(const std::string& base_url,
                                 const std::string& token,
                                 const SignalOptions& options,
                                 CredentialUrlPolicy policy,
                                 bool use_v1_path,
                                 bool reconnect,
                                 const std::string& participant_sid,
                                 const std::optional<std::vector<uint8_t>>& publisher_offer_sdp) {
    std::error_code admission_error;
    auto admitted = AdmitCredentialUrl(
        base_url, CredentialUrlKind::LiveKitBase, policy, admission_error);
    if (!admitted) throw std::system_error(admission_error);
    Url url = ConvertCredentialUrl(*admitted, CredentialUrlKind::WebSocket);
    
    std::string full_path = url.path;
    if (!full_path.empty() && full_path.back() == '/') {
        full_path.pop_back();
    }
    full_path += "/rtc";
    if (use_v1_path) {
        full_path += "/v1";
    }

    std::string query;
    if (!token.empty()) {
        query = "access_token=" + UrlEncode(token);
    }

    if (use_v1_path) {
        std::string join_req = CreateJoinRequestParam(options, reconnect, participant_sid, publisher_offer_sdp);
        if (!query.empty()) query += "&";
        query += "join_request=" + UrlEncode(join_req);
    } else {
        const ClientPlatformIdentity platform_identity = GetClientPlatformIdentity();
        const std::string os_name =
            platform_identity.os.empty() ? std::string(GetLivekitOsName()) : platform_identity.os;
        const std::string device_model =
            platform_identity.device_model.empty() ? std::string("PC") : platform_identity.device_model;
        std::stringstream ss;
        if (!query.empty()) ss << "&";
        ss << "sdk=cpp"
           << "&os=" << UrlEncode(os_name);
        if (!platform_identity.os_version.empty()) {
            ss << "&os_version=" << UrlEncode(platform_identity.os_version);
        }
        ss << "&device_model=" << UrlEncode(device_model)
           << "&protocol=" << kLiveKitSignalProtocolVersion
           << "&client_protocol=1"
           << "&auto_subscribe=" << (options.auto_subscribe ? "1" : "0")
           << "&adaptive_stream=" << (options.adaptive_stream ? "1" : "0");
        if (options.auto_subscribe_data_track.has_value()) {
            ss << "&auto_subscribe_data_track="
               << (*options.auto_subscribe_data_track ? "1" : "0");
        }
        if (options.sdk_options.sdk_version) {
            ss << "&version=" << *options.sdk_options.sdk_version;
        }
        if (reconnect) {
            ss << "&reconnect=1"
               << "&sid=" << participant_sid;
        }
        query += ss.str();
    }

    url.path = std::move(full_path);
    url.query = std::move(query);
    return FormatCredentialUrl(url);
}

asio::awaitable<ConnectResult> SignalClient::Connect(
                    std::string url_str,
                    std::string token,
                    SignalOptions options,
                    std::optional<std::vector<uint8_t>> publisher_offer_sdp,
                    SignalEventHandler event_handler) {
    auto executor = co_await asio::this_coro::executor;
    std::error_code admission_error;
    auto initial_url = AdmitCredentialUrl(
        url_str,
        CredentialUrlKind::LiveKitBase,
        CredentialUrlPolicy{options.allow_insecure_transport, false},
        admission_error);
    if (!initial_url) {
        co_return ConnectResult{nullptr, nullptr, admission_error};
    }

    auto client = std::make_shared<SignalClient>(
        FormatCredentialUrl(*initial_url), token, options, options.single_peer_connection,
        nullptr, event_handler, executor);
    client->secure_transport_required_ = initial_url->secure;
    
    client->ssl_ctx_ = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_client);
    EnsureSystemCertificatesLoaded(*client->ssl_ctx_, options.tls_trust_policy);
    client->ssl_ctx_->set_verify_mode(asio::ssl::verify_peer);
    
    try {
        std::shared_ptr<proto::JoinResponse> join_res = nullptr;
        std::error_code ec;
        try {
            join_res = co_await client->ConnectInternal(publisher_offer_sdp);
        } catch (const std::system_error& e) {
            ec = e.code();
        } catch (const std::exception&) {
            ec = std::make_error_code(std::errc::connection_aborted);
        } catch (...) {
            ec = std::make_error_code(std::errc::connection_aborted);
        }

        if (ec) {
            client->Close();
            co_return ConnectResult{nullptr, nullptr, ec};
        }
        
        client->join_response_ = join_res;
        client->StartHeartbeat();
        // NOTE: SetEventReady() is NOT called here. Room::Connect() will call it
        // after creating the subscriber PeerConnection, so that buffered events
        // (e.g., SFU Subscriber SDP Offer) are dispatched after the PC is ready.
        co_return ConnectResult{client, join_res, {}};
    } catch (...) {
        client->Close();
        co_return ConnectResult{nullptr, nullptr, std::make_error_code(std::errc::connection_aborted)};
    }
}

SignalClient::SignalClient(const std::string& url_str,
                           const std::string& token,
                           const SignalOptions& options,
                           bool single_pc_mode_active,
                           std::shared_ptr<proto::JoinResponse> join_response,
                           SignalEventHandler event_handler,
                           asio::any_io_executor executor)
    : url_(url_str), options_(options),
      single_pc_mode_active_(single_pc_mode_active),
      join_response_(join_response), event_handler_(event_handler),
      executor_(executor), token_(token),
      send_strand_(asio::make_strand(executor)),
      heartbeat_strand_(asio::make_strand(executor)) {
    last_received_time_.store(std::chrono::steady_clock::now());
}

SignalClient::~SignalClient() {
    Close();
}

asio::awaitable<RestartResult> SignalClient::Restart(
    std::optional<std::chrono::milliseconds> attempt_timeout) {
    reconnecting_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(event_buffer_mutex_);
        event_phase_ = EventDeliveryPhase::Buffering;
        buffered_events_.clear();
    }
    StopHeartbeat();
    
    std::shared_ptr<SignalStream> old_stream;
    {
        std::unique_lock<std::shared_mutex> lock(stream_mutex_);
        old_stream = std::move(stream_);
    }
    if (old_stream) {
        co_await old_stream->Close(false);
    }
    
    try {
        auto reconnect_res = co_await ReconnectInternal(attempt_timeout);
        co_return RestartResult{reconnect_res, {}};
    } catch (const std::system_error& e) {
        reconnecting_.store(false, std::memory_order_release);
        co_return RestartResult{nullptr, e.code()};
    } catch (const std::exception&) {
        reconnecting_.store(false, std::memory_order_release);
        co_return RestartResult{nullptr, std::make_error_code(std::errc::connection_aborted)};
    } catch (...) {
        reconnecting_.store(false, std::memory_order_release);
        co_return RestartResult{nullptr, std::make_error_code(std::errc::connection_aborted)};
    }
}

void SignalClient::SetReconnected() {
    reconnecting_.store(false, std::memory_order_release);
    FlushQueue();
}

void SignalClient::SetEventReady() {
    if (closed_.load(std::memory_order_acquire)) return;
    {
        std::lock_guard<std::mutex> lock(event_buffer_mutex_);
        if (event_phase_ != EventDeliveryPhase::Buffering) {
            return;
        }
        if (buffered_events_.empty()) {
            event_phase_ = EventDeliveryPhase::Ready;
            return;
        }
        event_phase_ = EventDeliveryPhase::Draining;
    }

    for (;;) {
        std::vector<std::shared_ptr<proto::SignalResponse>> pending;
        {
            std::lock_guard<std::mutex> lock(event_buffer_mutex_);
            if (buffered_events_.empty()) {
                event_phase_ = EventDeliveryPhase::Ready;
                return;
            }
            pending.swap(buffered_events_);
        }

        SignalEventHandler handler;
        {
            std::lock_guard lock(event_handler_mutex_);
            handler = event_handler_;
        }
        for (const auto& msg : pending) {
            if (closed_.load(std::memory_order_acquire)) return;
            SignalEvent event;
            event.type = SignalEvent::Message;
            event.message = msg;
            if (handler) handler(event);
        }
    }
}

bool SignalClient::CommitAttemptEventsOrOverflow(
    std::vector<std::shared_ptr<proto::SignalResponse>>&& events) {
    if (events.empty()) {
        return true;
    }
    std::vector<std::shared_ptr<proto::SignalResponse>> immediate_dispatch;
    {
        std::lock_guard<std::mutex> lock(event_buffer_mutex_);
        if (event_phase_ != EventDeliveryPhase::Ready) {
            if (buffered_events_.size() + events.size() > kMaxPreReadyBufferedEvents) {
                std::vector<std::shared_ptr<proto::SignalResponse>>{}.swap(buffered_events_);
                return false;
            }
            buffered_events_.insert(
                buffered_events_.end(),
                std::make_move_iterator(events.begin()),
                std::make_move_iterator(events.end()));
            return true;
        }
        immediate_dispatch = std::move(events);
    }

    SignalEventHandler handler;
    {
        std::lock_guard lock(event_handler_mutex_);
        handler = event_handler_;
    }
    for (const auto& msg : immediate_dispatch) {
        if (closed_.load(std::memory_order_acquire)) break;
        SignalEvent event;
        event.type = SignalEvent::Message;
        event.message = msg;
        if (handler) handler(event);
    }
    return true;
}

void SignalClient::EnqueueOrDispatchSignalMessage(std::shared_ptr<proto::SignalResponse> msg) {
    bool overflow = false;
    {
        std::lock_guard<std::mutex> lock(event_buffer_mutex_);
        if (event_phase_ != EventDeliveryPhase::Ready) {
            if (!msg->has_pong_resp() && !msg->has_pong()) {
                if (buffered_events_.size() >= kMaxPreReadyBufferedEvents) {
                    std::vector<std::shared_ptr<proto::SignalResponse>>{}.swap(buffered_events_);
                    overflow = true;
                } else {
                    buffered_events_.push_back(std::move(msg));
                }
            }
            if (!overflow) {
                return;
            }
        }
    }
    if (overflow) {
        HandleClose("pre-ready signal event buffer overflow");
        return;
    }

    SignalEvent event;
    event.type = SignalEvent::Message;
    event.message = std::move(msg);
    SignalEventHandler handler;
    {
        std::lock_guard lock(event_handler_mutex_);
        handler = event_handler_;
    }
    if (handler) handler(event);
}

static bool is_pass_through(const proto::SignalRequest& req) {
    return req.has_sync_state() ||
           req.has_trickle() ||
           req.has_offer() ||
           req.has_answer() ||
           req.has_simulate() ||
           req.has_leave() ||
           req.has_ping_req();
}

void SignalClient::EnqueueRequestLocked(proto::SignalRequest req) {
    if (queued_requests_.size() >= kMaxQueuedRequests) {
        queued_requests_.erase(queued_requests_.begin());
    }
    queued_requests_.push_back(std::move(req));
}

void SignalClient::Send(const proto::SignalRequest& req,
                        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    // Optional instrumentation is used only by SDP pass-through messages.
    if (!req.has_offer() && !req.has_answer()) trace.reset();
    auto send_trace = trace ? std::make_shared<diagnostic::SdpSendTrace>(trace, req.has_answer()) : nullptr;
    bool pass = is_pass_through(req);
    bool reconnecting = reconnecting_.load(std::memory_order_acquire);

    if (reconnecting && !pass) {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        EnqueueRequestLocked(req);
        return;
    }

    if (!reconnecting) {
        if (!pass) {
            bool queued = false;
            {
                std::lock_guard<std::mutex> lock(queue_mutex_);
                if (!queued_requests_.empty() || flush_in_progress_) {
                    EnqueueRequestLocked(req);
                    queued = true;
                }
            }
            if (queued) {
                FlushQueue();
                return;
            }
        } else {
            FlushQueue();
        }
    }

    std::shared_ptr<SignalStream> stream;
    {
        std::shared_lock<std::shared_mutex> lock(stream_mutex_);
        stream = stream_;
    }

    if (stream && stream->IsConnected()) {
        auto self = shared_from_this();
        livekit::safe_co_spawn(send_strand_, [self, stream, req, pass, send_trace]() -> asio::awaitable<void> {
            try {
                co_await stream->Send(req, send_trace);
            } catch (...) {
                if (send_trace) send_trace->Fail();
                if (!pass) {
                    std::lock_guard<std::mutex> lock(self->queue_mutex_);
                    self->EnqueueRequestLocked(req);
                }
            }
        });
    } else {
        if (send_trace) send_trace->Fail();
        if (!pass) {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            EnqueueRequestLocked(req);
        }
    }
}

asio::awaitable<void> SignalClient::SendAsync(const proto::SignalRequest& req,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    auto send_trace = trace ? std::make_shared<diagnostic::SdpSendTrace>(trace, req.has_answer()) : nullptr;
    std::shared_ptr<SignalStream> stream;
    {
        std::shared_lock<std::shared_mutex> lock(stream_mutex_);
        stream = stream_;
    }
    if (!stream || !stream->IsConnected()) {
        if (send_trace) send_trace->Fail();
        throw OperationError(OperationKind::Connect,
                             OperationErrorCode::SessionClosed,
                             "signal_send",
                             "signal stream is not connected",
                             true);
    }
    try {
        co_await stream->Send(req, send_trace);
    } catch (...) {
        if (send_trace) send_trace->Fail();
        throw;
    }
}

void SignalClient::SendUpdateTrackSettings(const std::string& track_sid,
                                             bool disabled,
                                             proto::VideoQuality quality,
                                             uint32_t width,
                                             uint32_t height,
                                             uint32_t fps,
                                             uint32_t priority) {
    proto::SignalRequest req;
    auto* settings = req.mutable_track_setting();
    settings->add_track_sids(track_sid);
    settings->set_disabled(disabled);
    settings->set_quality(quality);
    settings->set_width(width);
    settings->set_height(height);
    settings->set_fps(fps);
    settings->set_priority(priority);

    Send(req);
}

void SignalClient::SendUpdateSubscription(const std::vector<std::string>& track_sids, bool subscribe, const std::string& participant_sid) {
    proto::SignalRequest req;
    auto* sub = req.mutable_subscription();
    sub->set_subscribe(subscribe);
    for (const auto& sid : track_sids) {
        sub->add_track_sids(sid);
    }
    if (!participant_sid.empty()) {
        auto* pt = sub->add_participant_tracks();
        pt->set_participant_sid(participant_sid);
        for (const auto& sid : track_sids) {
            pt->add_track_sids(sid);
        }
    }

    Send(req);
}

void SignalClient::SendPublishDataTrackRequest(uint16_t pub_handle,
                                               const std::string& name,
                                               proto::Encryption::Type encryption) {
    proto::SignalRequest req;
    auto* pub = req.mutable_publish_data_track_request();
    pub->set_pub_handle(pub_handle);
    pub->set_name(name);
    pub->set_encryption(encryption);
    Send(req);
}

void SignalClient::SendUnpublishDataTrackRequest(uint16_t pub_handle) {
    proto::SignalRequest req;
    auto* unpub = req.mutable_unpublish_data_track_request();
    unpub->set_pub_handle(pub_handle);
    Send(req);
}

void SignalClient::SendUpdateDataSubscription(const std::string& track_sid,
                                              bool subscribe,
                                              std::optional<uint32_t> target_fps) {
    proto::SignalRequest req;
    auto* sub = req.mutable_update_data_subscription();
    auto* update = sub->add_updates();
    update->set_track_sid(track_sid);
    update->set_subscribe(subscribe);
    if (subscribe && target_fps.has_value()) {
        update->mutable_options()->set_target_fps(*target_fps);
    }
    Send(req);
}

void SignalClient::FlushQueue() {
    if (reconnecting_.load(std::memory_order_acquire)) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (queued_requests_.empty() || flush_in_progress_) {
            return;
        }
        flush_in_progress_ = true;
    }

    auto self = shared_from_this();
    livekit::safe_co_spawn(send_strand_, [self]() -> asio::awaitable<void> {
        struct FlushGuard {
            std::shared_ptr<SignalClient> client;
            bool active = true;
            void disarm() { active = false; }
            ~FlushGuard() {
                if (!active) return;
                std::lock_guard<std::mutex> lock(client->queue_mutex_);
                client->flush_in_progress_ = false;
            }
        } guard{self};

        for (;;) {
            if (self->reconnecting_.load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lock(self->queue_mutex_);
                self->flush_in_progress_ = false;
                guard.disarm();
                co_return;
            }

            std::shared_ptr<SignalStream> stream;
            {
                std::shared_lock<std::shared_mutex> lock(self->stream_mutex_);
                stream = self->stream_;
            }
            if (!stream || !stream->IsConnected()) {
                std::lock_guard<std::mutex> lock(self->queue_mutex_);
                self->flush_in_progress_ = false;
                guard.disarm();
                co_return;
            }

            proto::SignalRequest next;
            {
                std::lock_guard<std::mutex> lock(self->queue_mutex_);
                if (self->queued_requests_.empty()) {
                    self->flush_in_progress_ = false;
                    guard.disarm();
                    co_return;
                }
                next = std::move(self->queued_requests_.front());
                self->queued_requests_.erase(self->queued_requests_.begin());
            }

            try {
                co_await stream->Send(next);
            } catch (...) {
                std::lock_guard<std::mutex> lock(self->queue_mutex_);
                if (self->queued_requests_.size() < kMaxQueuedRequests) {
                    self->queued_requests_.insert(self->queued_requests_.begin(), std::move(next));
                }
                self->flush_in_progress_ = false;
                guard.disarm();
                co_return;
            }
        }
    });
}

void SignalClient::Close() {
    if (closed_.exchange(true, std::memory_order_acq_rel)) return;
    StopHeartbeat();
    {
        std::lock_guard lock(event_handler_mutex_);
        event_handler_ = nullptr;
    }
    
    std::shared_ptr<SignalStream> stream;
    {
        std::unique_lock<std::shared_mutex> lock(stream_mutex_);
        stream = stream_;
        stream_.reset();
    }

    if (stream) stream->Abort();
}

bool SignalClient::is_connected() const {
    std::shared_lock<std::shared_mutex> lock(stream_mutex_);
    return stream_ && stream_->IsConnected();
}

std::string SignalClient::url() const {
    std::lock_guard<std::mutex> lock(url_mutex_);
    return url_;
}

std::string SignalClient::token() const {
    std::lock_guard<std::mutex> lock(token_mutex_);
    return token_;
}

void SignalClient::UpdateToken(const std::string& token) {
    std::lock_guard<std::mutex> lock(token_mutex_);
    token_ = token;
}

bool SignalClient::SetOverrideUrl(const std::string& url_str) {
    const CredentialUrlPolicy policy{
        options_.allow_insecure_transport, secure_transport_required_};
    std::error_code admission_error;
    auto admitted = AdmitCredentialUrl(
        url_str, CredentialUrlKind::LiveKitBase, policy, admission_error);
    if (!admitted) {
        return false;
    }
    std::lock_guard<std::mutex> lock(url_mutex_);
    url_ = FormatCredentialUrl(*admitted);
    secure_transport_required_ = secure_transport_required_ || admitted->secure;
    return true;
}

void SignalClient::StartHeartbeat() {
    StopHeartbeat();
    if (closed_.load(std::memory_order_acquire)) return;
    const uint64_t generation =
        heartbeat_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
    heartbeat_active_ = true;
    last_received_time_ = std::chrono::steady_clock::now();

    uint32_t interval_sec = join_response_->ping_interval();
    uint32_t timeout_sec = join_response_->ping_timeout();
    if (interval_sec == 0) interval_sec = 20; 
    if (timeout_sec == 0) timeout_sec = 29;

    auto self = shared_from_this();
    livekit::safe_co_spawn(heartbeat_strand_, [self, interval_sec, timeout_sec, generation]() -> asio::awaitable<void> {
        co_await self->HeartbeatLoop(interval_sec, timeout_sec, generation);
    });
}

void SignalClient::StopHeartbeat() {
    heartbeat_active_ = false;
    heartbeat_generation_.fetch_add(1, std::memory_order_acq_rel);
    std::shared_ptr<asio::steady_timer> timer;
    {
        std::lock_guard lock(heartbeat_timer_mutex_);
        timer = heartbeat_timer_;
    }
    if (timer) {
        asio::post(heartbeat_strand_, [timer]() {
            std::error_code ec;
            timer->cancel(ec);
        });
    }
}

void SignalClient::HandleIncomingMessage(std::shared_ptr<proto::SignalResponse> msg) {
    if (closed_.load(std::memory_order_acquire)) return;
    last_received_time_.store(std::chrono::steady_clock::now(), std::memory_order_release);

    if (msg->has_refresh_token()) {
        UpdateToken(msg->refresh_token());
    } else if (msg->has_pong_resp()) {
        int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        int64_t rtt = now_ms - msg->pong_resp().last_ping_timestamp();
        last_rtt_.store(rtt, std::memory_order_release);
    } else if (msg->has_pong()) {
        return;
    }

    EnqueueOrDispatchSignalMessage(std::move(msg));
}

void SignalClient::HandleClose(const std::string& reason) {
    if (closed_.load(std::memory_order_acquire)) return;
    StopHeartbeat();
    
    SignalEvent event;
    event.type = SignalEvent::Close;
    event.close_reason = reason;
    SignalEventHandler handler;
    {
        std::lock_guard lock(event_handler_mutex_);
        handler = event_handler_;
    }
    if (handler) handler(event);
}

void SignalClient::HandleHeartbeatFailure(const std::error_code& error) {
    if (error == asio::error::operation_aborted) return;
    // The close event is an internal business channel. Output consumers must
    // derive their own safe summary without replacing this original detail.
    HandleClose("heartbeat timer error: " + error.message());
}

asio::awaitable<std::shared_ptr<proto::JoinResponse>> SignalClient::ConnectInternal(
    const std::optional<std::vector<uint8_t>>& publisher_offer_sdp) {
    std::optional<std::error_code> primary_error;
    const std::string base_url = url();
    try {
        co_return co_await ConnectAtUrlInternal(base_url, publisher_offer_sdp);
    } catch (const std::system_error& error) {
        primary_error = error.code();
    }
    co_return co_await FallbackRegionsInternal(*primary_error, publisher_offer_sdp);
}

asio::awaitable<std::shared_ptr<proto::JoinResponse>> SignalClient::ConnectAtUrlInternal(
    const std::string& base_url,
    const std::optional<std::vector<uint8_t>>& publisher_offer_sdp,
    bool allow_redirect) {
    const CredentialUrlPolicy policy{
        options_.allow_insecure_transport, secure_transport_required_};
    std::error_code admission_error;
    auto admitted_base = AdmitCredentialUrl(
        base_url, CredentialUrlKind::LiveKitBase, policy, admission_error);
    if (!admitted_base) throw std::system_error(admission_error);
    const CredentialUrlPolicy derived_policy =
        PolicyForDerivedCredentialUrl(policy, *admitted_base);
    const std::string canonical_base_url = FormatCredentialUrl(*admitted_base);
    const bool use_v1 = options_.single_peer_connection;
    const std::string tok = token();
    const std::string v1_or_v0_url = GetLivekitUrl(
        canonical_base_url, tok, options_, derived_policy,
        use_v1, false, "", publisher_offer_sdp);

    std::optional<std::error_code> first_error;
    std::shared_ptr<proto::JoinResponse> response;
    const size_t max_attempts = 1 + options_.initial_connect_retries;
    for (size_t attempt = 0; attempt < max_attempts; ++attempt) {
        first_error.reset();
        try {
            response = co_await TryConnectInternal(v1_or_v0_url);
            break;
        } catch (const std::system_error& error) {
            first_error = error.code();
        }
        if (use_v1 && IsWebSocketHttpStatus(*first_error, 404)) {
            break;
        }
        const bool can_retry = attempt + 1 < max_attempts &&
                               !closed_.load(std::memory_order_acquire) &&
                               IsRetryableSignalConnectError(*first_error);
        if (!can_retry) {
            break;
        }
        try {
            co_await ValidateInternal(v1_or_v0_url, tok);
        } catch (const std::system_error& validate_error) {
            if (validate_error.code() == std::make_error_code(std::errc::permission_denied) ||
                validate_error.code() == std::make_error_code(std::errc::invalid_argument)) {
                throw;
            }
        }
        if (options_.initial_connect_retry_delay > std::chrono::milliseconds::zero()) {
            auto executor = co_await asio::this_coro::executor;
            asio::steady_timer retry_timer(executor);
            retry_timer.expires_after(options_.initial_connect_retry_delay);
            co_await retry_timer.async_wait(asio::use_awaitable);
        }
        if (closed_.load(std::memory_order_acquire)) {
            throw std::system_error(asio::error::operation_aborted);
        }
    }

    if (response) {
        if (!response->alternative_url().empty()) {
            std::error_code redirect_error;
            auto redirect = AdmitCredentialUrl(
                response->alternative_url(), CredentialUrlKind::LiveKitBase,
                derived_policy, redirect_error);
            if (!redirect) throw std::system_error(redirect_error);
            const std::string redirect_url = FormatCredentialUrl(*redirect);
            if (!allow_redirect || redirect_url == canonical_base_url) {
                throw std::system_error(std::make_error_code(std::errc::too_many_links));
            }
            std::shared_ptr<SignalStream> redirected_stream;
            {
                std::unique_lock<std::shared_mutex> lock(stream_mutex_);
                redirected_stream = std::move(stream_);
            }
            if (redirected_stream) co_await redirected_stream->Close(false);
            auto redirected = co_await ConnectAtUrlInternal(
                redirect_url, publisher_offer_sdp, false);
            co_return redirected;
        }
        {
            std::lock_guard<std::mutex> lock(url_mutex_);
            url_ = canonical_base_url;
        }
        secure_transport_required_ = secure_transport_required_ || admitted_base->secure;
        single_pc_mode_active_ = use_v1;
        co_return response;
    }

    // /rtc/v1 being absent is the only compatibility signal that permits
    // protocol downgrade. Authentication, overload, timeout and transport
    // failures must remain visible and must never be hidden by a v0 retry.
    if (!use_v1 || !IsWebSocketHttpStatus(*first_error, 404)) {
        co_await ValidateInternal(v1_or_v0_url, tok);
        throw std::system_error(*first_error);
    }

    const std::string v0_url = GetLivekitUrl(
        canonical_base_url, tok, options_, derived_policy,
        false, false, "", std::nullopt);
    std::optional<std::error_code> v0_error;
    response.reset();
    try {
        response = co_await TryConnectInternal(v0_url);
    } catch (const std::system_error& error) {
        v0_error = error.code();
    }
    if (response) {
        if (!response->alternative_url().empty()) {
            std::error_code redirect_error;
            auto redirect = AdmitCredentialUrl(
                response->alternative_url(), CredentialUrlKind::LiveKitBase,
                derived_policy, redirect_error);
            if (!redirect) throw std::system_error(redirect_error);
            const std::string redirect_url = FormatCredentialUrl(*redirect);
            if (!allow_redirect || redirect_url == canonical_base_url) {
                throw std::system_error(std::make_error_code(std::errc::too_many_links));
            }
            std::shared_ptr<SignalStream> redirected_stream;
            {
                std::unique_lock<std::shared_mutex> lock(stream_mutex_);
                redirected_stream = std::move(stream_);
            }
            if (redirected_stream) co_await redirected_stream->Close(false);
            auto redirected = co_await ConnectAtUrlInternal(
                redirect_url, publisher_offer_sdp, false);
            co_return redirected;
        }
        {
            std::lock_guard<std::mutex> lock(url_mutex_);
            url_ = canonical_base_url;
        }
        secure_transport_required_ = secure_transport_required_ || admitted_base->secure;
        single_pc_mode_active_ = false;
        co_return response;
    }
    co_await ValidateInternal(v0_url, tok);
    throw std::system_error(*v0_error);
}

asio::awaitable<std::shared_ptr<proto::ReconnectResponse>> SignalClient::ReconnectInternal(
    std::optional<std::chrono::milliseconds> attempt_timeout) {
    const auto total_timeout = attempt_timeout.value_or(
        options_.connect_timeout + options_.reconnect_timeout);
    const auto deadline = std::chrono::steady_clock::now() + total_timeout;
    std::string sid = join_response_->participant().sid();
    std::string tok = this->token();
    const CredentialUrlPolicy policy{
        options_.allow_insecure_transport, secure_transport_required_};
    std::string reconnect_url = GetLivekitUrl(
        url(), tok, options_, policy,
        single_pc_mode_active_, true, sid, std::nullopt);
    
    auto connect_budget = std::min(
        options_.connect_timeout,
        std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()));
    if (connect_budget <= std::chrono::milliseconds::zero()) {
        throw std::system_error(std::make_error_code(std::errc::timed_out));
    }
    auto connect_res = co_await SignalStream::Connect(
        *ssl_ctx_, reconnect_url, tok, connect_budget, policy);
    if (connect_res.error) {
        throw std::system_error(connect_res.error);
    }
    auto stream = connect_res.stream;
    
    auto executor = co_await asio::this_coro::executor;
    auto timer = std::make_shared<asio::steady_timer>(executor);
    auto response_budget = std::min(
        options_.reconnect_timeout,
        std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()));
    if (response_budget <= std::chrono::milliseconds::zero()) {
        stream->Abort();
        throw std::system_error(std::make_error_code(std::errc::timed_out));
    }
    timer->expires_after(response_budget);
    
    auto wait_state = std::make_shared<ReconnectWaitState>();
    
    stream->SetOnMessage([this, timer, wait_state](std::shared_ptr<proto::SignalResponse> msg) {
        if (msg->has_reconnect()) {
            {
                std::lock_guard lock(wait_state->mutex);
                wait_state->response = std::make_shared<proto::ReconnectResponse>(msg->reconnect());
            }
            timer->cancel();
        } else if (msg->has_leave()) {
            {
                std::lock_guard lock(wait_state->mutex);
                wait_state->got_leave = true;
            }
            timer->cancel();
        } else {
            if (msg->has_refresh_token()) {
                UpdateToken(msg->refresh_token());
            }
            if (!msg->has_pong_resp() && !msg->has_pong()) {
                bool overflow = false;
                {
                    std::lock_guard lock(wait_state->mutex);
                    if (wait_state->attempt_events.size() >= kMaxPreReadyBufferedEvents) {
                        wait_state->buffer_overflow = true;
                        overflow = true;
                    } else {
                        wait_state->attempt_events.push_back(msg);
                    }
                }
                if (overflow) {
                    timer->cancel();
                }
            }
        }
    });
    
    stream->SetOnClose([timer, wait_state](const std::string& reason) {
        {
            std::lock_guard lock(wait_state->mutex);
            wait_state->close_reason = reason;
        }
        timer->cancel();
    });
    
    stream->StartRead();
    
    try {
        co_await timer->async_wait(asio::use_awaitable);
        stream->Abort();
        throw std::system_error(std::make_error_code(std::errc::timed_out));
    } catch (const std::system_error& e) {
        if (e.code() == asio::error::operation_aborted) {
            std::shared_ptr<proto::ReconnectResponse> rec_res;
            std::vector<std::shared_ptr<proto::SignalResponse>> attempt_events;
            std::string close_reason;
            bool got_leave = false;
            bool overflow = false;
            {
                std::lock_guard lock(wait_state->mutex);
                rec_res = wait_state->response;
                attempt_events = std::move(wait_state->attempt_events);
                close_reason = wait_state->close_reason;
                got_leave = wait_state->got_leave;
                overflow = wait_state->buffer_overflow;
            }
            if (overflow) {
                stream->Abort();
                throw std::system_error(
                    std::make_error_code(std::errc::no_buffer_space),
                    "reconnect signal event buffer overflow");
            }
            if (rec_res) {
                if (!CommitAttemptEventsOrOverflow(std::move(attempt_events))) {
                    stream->Abort();
                    throw std::system_error(
                        std::make_error_code(std::errc::no_buffer_space),
                        "reconnect signal event buffer overflow");
                }
                {
                    std::unique_lock<std::shared_mutex> lock(stream_mutex_);
                    stream_ = stream;
                }
                stream_->SetOnMessage([c = weak_from_this()](std::shared_ptr<proto::SignalResponse> msg) {
                    if (auto client_ptr = c.lock()) {
                        client_ptr->HandleIncomingMessage(msg);
                    }
                });
                stream_->SetOnClose([c = weak_from_this()](const std::string& reason) {
                    if (auto client_ptr = c.lock()) {
                        client_ptr->HandleClose(reason);
                    }
                });
                
                StartHeartbeat();
                co_return rec_res;
            } else {
                stream->Abort();
                throw std::system_error(std::make_error_code(std::errc::connection_aborted), got_leave ? "leave" : close_reason);
            }
        } else {
            throw;
        }
    }
}

asio::awaitable<std::shared_ptr<proto::JoinResponse>> SignalClient::TryConnectInternal(const std::string& connect_url) {
    auto connect_res = co_await SignalStream::Connect(
        *ssl_ctx_, connect_url, token(), options_.connect_timeout,
        CredentialUrlPolicy{
            options_.allow_insecure_transport, secure_transport_required_});
    if (connect_res.error) {
        throw std::system_error(connect_res.error);
    }
    auto stream = connect_res.stream;
    
    auto executor = co_await asio::this_coro::executor;
    auto timer = std::make_shared<asio::steady_timer>(executor);
    timer->expires_after(options_.connect_timeout);
    
    auto wait_state = std::make_shared<JoinWaitState>();
    
    stream->SetOnMessage([this, timer, wait_state](std::shared_ptr<proto::SignalResponse> msg) {
        if (msg->has_join()) {
            {
                std::lock_guard lock(wait_state->mutex);
                wait_state->response = std::make_shared<proto::JoinResponse>(msg->join());
            }
            timer->cancel();
        } else {
            if (msg->has_refresh_token()) {
                UpdateToken(msg->refresh_token());
            }
            if (!msg->has_pong_resp() && !msg->has_pong()) {
                bool overflow = false;
                {
                    std::lock_guard lock(wait_state->mutex);
                    if (wait_state->attempt_events.size() >= kMaxPreReadyBufferedEvents) {
                        wait_state->buffer_overflow = true;
                        overflow = true;
                    } else {
                        wait_state->attempt_events.push_back(msg);
                    }
                }
                if (overflow) {
                    timer->cancel();
                }
            }
        }
    });
    
    stream->SetOnClose([timer, wait_state](const std::string& reason) {
        {
            std::lock_guard lock(wait_state->mutex);
            wait_state->close_reason = reason;
        }
        timer->cancel();
    });
    
    stream->StartRead();
    
    try {
        co_await timer->async_wait(asio::use_awaitable);
        stream->Abort();
        throw std::system_error(std::make_error_code(std::errc::timed_out));
    } catch (const std::system_error& e) {
        if (e.code() == asio::error::operation_aborted) {
            std::shared_ptr<proto::JoinResponse> join_res;
            std::vector<std::shared_ptr<proto::SignalResponse>> attempt_events;
            std::string close_reason;
            bool overflow = false;
            {
                std::lock_guard lock(wait_state->mutex);
                join_res = wait_state->response;
                attempt_events = std::move(wait_state->attempt_events);
                close_reason = wait_state->close_reason;
                overflow = wait_state->buffer_overflow;
            }
            if (overflow) {
                stream->Abort();
                throw std::system_error(
                    std::make_error_code(std::errc::no_buffer_space),
                    "handshake signal event buffer overflow");
            }
            if (join_res) {
                if (!join_res->alternative_url().empty()) {
                    stream->SetOnMessage(nullptr);
                    stream->SetOnClose(nullptr);
                    {
                        std::unique_lock<std::shared_mutex> lock(stream_mutex_);
                        stream_ = stream;
                    }
                    co_return join_res;
                }
                if (!CommitAttemptEventsOrOverflow(std::move(attempt_events))) {
                    stream->Abort();
                    throw std::system_error(
                        std::make_error_code(std::errc::no_buffer_space),
                        "handshake signal event buffer overflow");
                }
                {
                    std::unique_lock<std::shared_mutex> lock(stream_mutex_);
                    stream_ = stream;
                }
                stream_->SetOnMessage([c = weak_from_this()](std::shared_ptr<proto::SignalResponse> msg) {
                    if (auto client_ptr = c.lock()) {
                        client_ptr->HandleIncomingMessage(msg);
                    }
                });
                stream_->SetOnClose([c = weak_from_this()](const std::string& reason) {
                    if (auto client_ptr = c.lock()) {
                        client_ptr->HandleClose(reason);
                    }
                });
                co_return join_res;
            } else {
                throw std::system_error(std::make_error_code(std::errc::connection_aborted), close_reason);
            }
        } else {
            throw;
        }
    }
}

asio::awaitable<std::shared_ptr<proto::JoinResponse>> SignalClient::FallbackRegionsInternal(
    const std::error_code& last_error,
    const std::optional<std::vector<uint8_t>>& publisher_offer_sdp) {
    
    std::vector<std::string> fallback_urls = co_await RegionUrlProvider::FetchRegionUrls(
        *ssl_ctx_, url(), token(),
        CredentialUrlPolicy{
            options_.allow_insecure_transport, secure_transport_required_});
    if (fallback_urls.empty()) {
        throw std::system_error(last_error);
    }
    
    for (size_t i = 0; i < fallback_urls.size(); ++i) {
        try {
            co_return co_await ConnectAtUrlInternal(fallback_urls[i], publisher_offer_sdp);
        } catch (const std::system_error&) {
            if (i == fallback_urls.size() - 1) {
                throw;
            }
        }
    }
    throw std::system_error(last_error);
}

asio::awaitable<void> SignalClient::ValidateInternal(const std::string& url_str, const std::string& token) {
    const CredentialUrlPolicy policy{
        options_.allow_insecure_transport, secure_transport_required_};
    std::error_code admission_error;
    auto admitted = AdmitCredentialUrl(
        url_str, CredentialUrlKind::WebSocket, policy, admission_error);
    if (!admitted) throw std::system_error(admission_error);
    Url url = ConvertCredentialUrl(*admitted, CredentialUrlKind::Http);
    std::string val_path = url.path;
    if (!val_path.empty() && val_path.back() == '/') val_path.pop_back();
    if (val_path.ends_with("/v1")) {
        val_path.resize(val_path.size() - 3);
    }
    val_path += "/validate";
    
    url.path = std::move(val_path);
    const std::string val_url = FormatCredentialUrl(url);

    const auto validate_timeout = options_.initial_connect_retries > 0
        ? std::min(options_.connect_timeout,
                   std::chrono::milliseconds(std::chrono::seconds(8)))
        : std::chrono::milliseconds(std::chrono::seconds(3));
    HttpResponse res = co_await HttpClient::Get(
        *ssl_ctx_, val_url, token, validate_timeout, policy);
    if (res.status_code >= 400) {
        throw std::system_error(std::make_error_code(std::errc::permission_denied));
    }
}

asio::awaitable<void> SignalClient::HeartbeatLoop(
    uint32_t interval_sec,
    uint32_t timeout_sec,
    uint64_t generation) {
    auto executor = co_await asio::this_coro::executor;
    auto timer = std::make_shared<asio::steady_timer>(executor);
    {
        std::lock_guard lock(heartbeat_timer_mutex_);
        if (generation != heartbeat_generation_.load(std::memory_order_acquire)) co_return;
        heartbeat_timer_ = timer;
    }
    
    try {
        while (heartbeat_active_.load(std::memory_order_acquire) &&
               generation == heartbeat_generation_.load(std::memory_order_acquire)) {
            timer->expires_after(std::chrono::seconds(interval_sec));
            co_await timer->async_wait(asio::use_awaitable);
            
            if (!heartbeat_active_.load(std::memory_order_acquire) ||
                generation != heartbeat_generation_.load(std::memory_order_acquire)) {
                break;
            }
            
            int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            
            proto::SignalRequest req;
            auto* ping = req.mutable_ping_req();
            ping->set_timestamp(now_ms);
            ping->set_rtt(last_rtt_.load(std::memory_order_acquire));
            
            Send(req);

            auto last_recv = last_received_time_.load(std::memory_order_acquire);
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - last_recv).count();
            
            if (elapsed > static_cast<int64_t>(timeout_sec)) {
                HandleClose("ping timeout");
                break;
            }
        }
    } catch (const std::system_error& e) {
        if (generation == heartbeat_generation_.load(std::memory_order_acquire)) {
            HandleHeartbeatFailure(e.code());
        }
    }
    {
        std::lock_guard lock(heartbeat_timer_mutex_);
        if (heartbeat_timer_ == timer) heartbeat_timer_.reset();
    }
}

} // namespace livekit
