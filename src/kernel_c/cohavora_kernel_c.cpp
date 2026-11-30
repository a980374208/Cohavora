#include "cohavora_kernel_c.h"

#include "core/data_stream.h"
#include "core/data_track.h"
#include "core/local_audio_track.h"
#include "core/local_video_track.h"
#include "core/operation.h"
#include "core/room.h"
#include "core/whiteboard/whiteboard_document.h"
#include "core/whiteboard/whiteboard_protocol.h"
#include "core/whiteboard/whiteboard_session_controller.h"
#include "e2ee/frame_cryptor.h"
#include "e2ee/key_provider.h"
#include "kernel/kernel_runtime.h"
#include "render/owned_i420_frame.h"
#include "rpc/rpc_types.h"
#include "rtc/audio_source.h"
#include "rtc/video_source.h"
#include "rtc/webrtc_manager.h"
#include "telemetry/log_redaction.h"

#include <asio.hpp>
#include <asio/ssl.hpp>
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

struct cohavora_video_frame {
    std::atomic<uint32_t> ref_count{1};
    livekit::render::OwnedI420Frame::Ptr i420;
    bool has_native = false;
    lk_native_frame_descriptor native_desc{};
};

namespace {

namespace wb = livekit::whiteboard;

constexpr std::size_t kMaxTlsChainDepth = 16;
constexpr std::size_t kMaxTlsDerCertBytes = 64 * 1024;
constexpr std::size_t kMaxPemBundleBytes = 2 * 1024 * 1024;
constexpr std::size_t kMaxRpcResponsePayloadBytes = 64 * 1024;

using BioPtr = std::unique_ptr<BIO, decltype(&BIO_free)>;
using X509Ptr = std::unique_ptr<X509, decltype(&X509_free)>;
using X509StorePtr = std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)>;

bool IsNullOrEmpty(const char* value) noexcept {
    return value == nullptr || value[0] == '\0';
}

template <typename T>
bool HasValidStructSize(const T* ptr) noexcept {
    return ptr != nullptr && ptr->struct_size == sizeof(T);
}

bool IsDefaultZeroTlsConfig(const cohavora_tls_trust_config& cfg) noexcept {
    return cfg.struct_size == 0 &&
           cfg.mode == COHAVORA_TLS_TRUST_SYSTEM_DEFAULT &&
           cfg.ca_pem == nullptr &&
           cfg.ca_pem_len == 0 &&
           cfg.verify_fn == nullptr &&
           cfg.verify_user_data == nullptr;
}

std::string NormalizeAsciiLower(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

cohavora_connection_state MapConnectionState(livekit::ConnectionState state) noexcept {
    switch (state) {
    case livekit::ConnectionState::Disconnected:
        return COHAVORA_CONNECTION_DISCONNECTED;
    case livekit::ConnectionState::Connecting:
        return COHAVORA_CONNECTION_CONNECTING;
    case livekit::ConnectionState::Connected:
        return COHAVORA_CONNECTION_CONNECTED;
    case livekit::ConnectionState::Reconnecting:
        return COHAVORA_CONNECTION_RECONNECTING;
    }
    return COHAVORA_CONNECTION_DISCONNECTED;
}

cohavora_whiteboard_state MapWhiteboardState(wb::CollaborationState state) noexcept {
    switch (state) {
    case wb::CollaborationState::Synchronizing:
        return COHAVORA_WHITEBOARD_SYNCHRONIZING;
    case wb::CollaborationState::Ready:
        return COHAVORA_WHITEBOARD_READY;
    case wb::CollaborationState::ReadOnly:
        return COHAVORA_WHITEBOARD_READ_ONLY;
    case wb::CollaborationState::Frozen:
        return COHAVORA_WHITEBOARD_FROZEN;
    case wb::CollaborationState::Retired:
        return COHAVORA_WHITEBOARD_RETIRED;
    }
    return COHAVORA_WHITEBOARD_RETIRED;
}

int32_t MapTrackKind(livekit::TrackKind kind) noexcept {
    switch (kind) {
    case livekit::TrackKind::Audio:
        return COHAVORA_TRACK_KIND_AUDIO;
    case livekit::TrackKind::Video:
        return COHAVORA_TRACK_KIND_VIDEO;
    case livekit::TrackKind::Unknown:
        return COHAVORA_TRACK_KIND_UNKNOWN;
    }
    return COHAVORA_TRACK_KIND_UNKNOWN;
}

int32_t MapTrackSource(livekit::TrackSource source) noexcept {
    switch (source) {
    case livekit::TrackSource::Camera:
        return COHAVORA_TRACK_SOURCE_CAMERA;
    case livekit::TrackSource::Microphone:
        return COHAVORA_TRACK_SOURCE_MICROPHONE;
    case livekit::TrackSource::ScreenShareVideo:
        return COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO;
    case livekit::TrackSource::ScreenShareAudio:
        return COHAVORA_TRACK_SOURCE_SCREEN_SHARE_AUDIO;
    case livekit::TrackSource::Unknown:
        return COHAVORA_TRACK_SOURCE_UNKNOWN;
    }
    return COHAVORA_TRACK_SOURCE_UNKNOWN;
}

std::optional<livekit::TrackSource> ParseTrackSource(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_TRACK_SOURCE_UNKNOWN:
        return livekit::TrackSource::Unknown;
    case COHAVORA_TRACK_SOURCE_CAMERA:
        return livekit::TrackSource::Camera;
    case COHAVORA_TRACK_SOURCE_MICROPHONE:
        return livekit::TrackSource::Microphone;
    case COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO:
        return livekit::TrackSource::ScreenShareVideo;
    case COHAVORA_TRACK_SOURCE_SCREEN_SHARE_AUDIO:
        return livekit::TrackSource::ScreenShareAudio;
    default:
        return std::nullopt;
    }
}

std::optional<livekit::EncryptionType> ParseEncryptionType(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_E2EE_ENCRYPTION_NONE:
        return livekit::EncryptionType::NONE;
    case COHAVORA_E2EE_ENCRYPTION_GCM:
        return livekit::EncryptionType::GCM;
    case COHAVORA_E2EE_ENCRYPTION_CUSTOM:
        return livekit::EncryptionType::CUSTOM;
    default:
        return std::nullopt;
    }
}

int32_t MapEncryptionType(livekit::EncryptionType type) noexcept {
    switch (type) {
    case livekit::EncryptionType::NONE:
        return COHAVORA_E2EE_ENCRYPTION_NONE;
    case livekit::EncryptionType::GCM:
        return COHAVORA_E2EE_ENCRYPTION_GCM;
    case livekit::EncryptionType::CUSTOM:
        return COHAVORA_E2EE_ENCRYPTION_CUSTOM;
    }
    return COHAVORA_E2EE_ENCRYPTION_NONE;
}

int32_t MapEncryptionState(livekit::EncryptionState state) noexcept {
    switch (state) {
    case livekit::EncryptionState::NEW:
        return COHAVORA_E2EE_STATE_NEW;
    case livekit::EncryptionState::OK:
        return COHAVORA_E2EE_STATE_OK;
    case livekit::EncryptionState::ENCRYPTION_FAILED:
        return COHAVORA_E2EE_STATE_ENCRYPTION_FAILED;
    case livekit::EncryptionState::DECRYPTION_FAILED:
        return COHAVORA_E2EE_STATE_DECRYPTION_FAILED;
    case livekit::EncryptionState::MISSING_KEY:
        return COHAVORA_E2EE_STATE_MISSING_KEY;
    case livekit::EncryptionState::INTERNAL_ERROR:
        return COHAVORA_E2EE_STATE_INTERNAL_ERROR;
    case livekit::EncryptionState::KEY_RATCHETED:
        return COHAVORA_E2EE_STATE_KEY_RATCHETED;
    }
    return COHAVORA_E2EE_STATE_INTERNAL_ERROR;
}

std::pair<cohavora_status, std::string> MapOperationError(
    const livekit::OperationError& err,
    cohavora_status default_status = COHAVORA_STATUS_CONNECT_FAILED) {
    const std::string stage = livekit::secure_log::SanitizeForOutput(err.stage());
    switch (err.code()) {
    case livekit::OperationErrorCode::Cancelled:
    case livekit::OperationErrorCode::SessionClosed:
        return {COHAVORA_STATUS_CANCELLED, stage.empty() ? "cancelled" : "cancelled:" + stage};
    case livekit::OperationErrorCode::InvalidState:
    case livekit::OperationErrorCode::SessionInvalid:
        return {COHAVORA_STATUS_INVALID_STATE, stage.empty() ? "invalid_state" : "invalid_state:" + stage};
    case livekit::OperationErrorCode::EncryptionFailed:
        if (livekit::IsE2eeMediaBackendAvailable()) {
            return {COHAVORA_STATUS_E2EE_FAILED, stage.empty() ? "e2ee_failed" : "e2ee_failed:" + stage};
        }
        return {COHAVORA_STATUS_E2EE_UNAVAILABLE, stage.empty() ? "e2ee_unavailable" : "e2ee_unavailable:" + stage};
    case livekit::OperationErrorCode::EncryptionCodecUnsupported:
        return {COHAVORA_STATUS_UNSUPPORTED, stage.empty() ? "e2ee_codec_unsupported" : "e2ee_codec_unsupported:" + stage};
    case livekit::OperationErrorCode::EncryptionKeyUnavailable:
        return {COHAVORA_STATUS_E2EE_FAILED, stage.empty() ? "e2ee_key_unavailable" : "e2ee_key_unavailable:" + stage};
    case livekit::OperationErrorCode::JoinTimeout:
    case livekit::OperationErrorCode::PeerConnectionTimeout:
    case livekit::OperationErrorCode::TrackPublishTimeout:
    case livekit::OperationErrorCode::TrackUnpublishTimeout:
        return {COHAVORA_STATUS_TIMEOUT, stage.empty() ? "timed_out" : "timed_out:" + stage};
    default:
        return {default_status, stage.empty() ? "operation_failed" : "operation_failed:" + stage};
    }
}

std::pair<cohavora_status, std::string> MapConnectException(const std::exception_ptr& ep) {
    try {
        if (ep) {
            std::rethrow_exception(ep);
        }
    } catch (const livekit::OperationError& err) {
        return MapOperationError(err, COHAVORA_STATUS_CONNECT_FAILED);
    } catch (const std::system_error& err) {
        if (err.code() == asio::error::operation_aborted) {
            return {COHAVORA_STATUS_CANCELLED, "operation_aborted"};
        }
        return {COHAVORA_STATUS_CONNECT_FAILED,
                livekit::secure_log::ErrorCodeSummary(
                    "connect", err.code().value(), err.code().category().name())};
    } catch (...) {
        return {COHAVORA_STATUS_CONNECT_FAILED,
                livekit::secure_log::ExceptionSummary("room_connect")};
    }
    return {COHAVORA_STATUS_INTERNAL_ERROR, "internal_error"};
}

cohavora_status MapPublishDataTrackError(livekit::PublishDataTrackErrorCode code) noexcept {
    switch (code) {
    case livekit::PublishDataTrackErrorCode::Timeout:
        return COHAVORA_STATUS_TIMEOUT;
    case livekit::PublishDataTrackErrorCode::Disconnected:
        return COHAVORA_STATUS_DISCONNECTED;
    case livekit::PublishDataTrackErrorCode::InvalidName:
    case livekit::PublishDataTrackErrorCode::InvalidHandle:
    case livekit::PublishDataTrackErrorCode::DuplicateName:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    case livekit::PublishDataTrackErrorCode::NotAllowed:
        return COHAVORA_STATUS_INVALID_STATE;
    case livekit::PublishDataTrackErrorCode::LimitReached:
        return COHAVORA_STATUS_QUEUE_FULL;
    default:
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status MapTryPushError(livekit::LocalDataTrackTryPushErrorCode code) noexcept {
    switch (code) {
    case livekit::LocalDataTrackTryPushErrorCode::QueueFull:
        return COHAVORA_STATUS_QUEUE_FULL;
    case livekit::LocalDataTrackTryPushErrorCode::EncryptionFailed:
        return COHAVORA_STATUS_E2EE_FAILED;
    case livekit::LocalDataTrackTryPushErrorCode::TrackUnpublished:
        return COHAVORA_STATUS_INVALID_STATE;
    case livekit::LocalDataTrackTryPushErrorCode::InvalidHandle:
    case livekit::LocalDataTrackTryPushErrorCode::PayloadTooLarge:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    default:
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

// Parse all X.509 certificates from a PEM buffer. Returns an empty vector if
// any invalid bytes are present or no certificate was parsed.
std::vector<X509Ptr> ParsePemCertificates(std::string_view pem) {
    std::vector<X509Ptr> certs;
    if (pem.empty() || pem.size() > kMaxPemBundleBytes) {
        return certs;
    }

    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    if (!bio) {
        return certs;
    }

    ERR_clear_error();
    while (true) {
        X509Ptr cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
        if (!cert) {
            const unsigned long err = ERR_peek_last_error();
            if (ERR_GET_REASON(err) == PEM_R_NO_START_LINE && !certs.empty()) {
                ERR_clear_error();
                break;
            }
            ERR_clear_error();
            certs.clear();
            return certs;
        }
        certs.push_back(std::move(cert));
    }
    ERR_clear_error();
    return certs;
}

bool ValidateCertValidityWindow(const X509* cert) noexcept {
    if (!cert) return false;
    const ASN1_TIME* not_before = X509_get0_notBefore(cert);
    const ASN1_TIME* not_after = X509_get0_notAfter(cert);
    if (!not_before || !not_after) return false;
    return X509_cmp_current_time(not_before) < 0 && X509_cmp_current_time(not_after) > 0;
}

bool ValidateLeafHostnameOrIp(X509* leaf, const char* host) noexcept {
    if (!leaf || IsNullOrEmpty(host)) return false;
    std::error_code ip_ec;
    (void)asio::ip::make_address(host, ip_ec);
    if (!ip_ec) {
        return X509_check_ip_asc(leaf, host, 0) == 1;
    }
    return X509_check_host(leaf, host, std::strlen(host), 0, nullptr) == 1;
}

bool SerializeDerCert(X509* cert, std::vector<uint8_t>& out_der) {
    if (!cert) return false;
    const int len = i2d_X509(cert, nullptr);
    if (len <= 0 || static_cast<std::size_t>(len) > kMaxTlsDerCertBytes) {
        return false;
    }
    out_der.resize(static_cast<std::size_t>(len));
    unsigned char* dst = out_der.data();
    return i2d_X509(cert, &dst) == len;
}

struct TlsCallbackState {
    std::mutex mutex;
    std::condition_variable cv;
    bool active = true;
    std::size_t in_flight = 0;
    cohavora_tls_verify_fn verify_fn = nullptr;
    void* user_data = nullptr;

    void ShutdownAndDrain() {
        std::unique_lock lock(mutex);
        active = false;
        cv.wait(lock, [this] { return in_flight == 0; });
        verify_fn = nullptr;
        user_data = nullptr;
    }
};

struct InFlightGuard {
    TlsCallbackState* state;
    ~InFlightGuard() {
        std::lock_guard lock(state->mutex);
        if (state->in_flight > 0) {
            --state->in_flight;
        }
        state->cv.notify_all();
    }
};

void FreeTlsCallbackStateExData(
    void* /*parent*/, void* ptr, CRYPTO_EX_DATA* /*ad*/,
    int /*idx*/, long /*argl*/, void* /*argp*/) {
    delete static_cast<std::shared_ptr<TlsCallbackState>*>(ptr);
}

int TlsCallbackStateExIndex() {
    static const int idx = SSL_CTX_get_ex_new_index(
        0, nullptr, nullptr, nullptr, &FreeTlsCallbackStateExData);
    return idx;
}

int HostTlsCertVerifyCallback(X509_STORE_CTX* store_ctx, void* arg) {
    auto* raw_state = static_cast<TlsCallbackState*>(arg);
    if (!store_ctx || !raw_state) {
        return 0;
    }

    cohavora_tls_verify_fn verify_fn = nullptr;
    void* user_data = nullptr;
    {
        std::lock_guard lock(raw_state->mutex);
        if (!raw_state->active || !raw_state->verify_fn) {
            X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
            return 0;
        }
        ++raw_state->in_flight;
        verify_fn = raw_state->verify_fn;
        user_data = raw_state->user_data;
    }
    InFlightGuard guard{raw_state};

    SSL* ssl = static_cast<SSL*>(
        X509_STORE_CTX_get_ex_data(store_ctx, SSL_get_ex_data_X509_STORE_CTX_idx()));
    const char* host = ssl ? SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name) : nullptr;
    X509* leaf = X509_STORE_CTX_get0_cert(store_ctx);
    if (!leaf || IsNullOrEmpty(host)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_HOSTNAME_MISMATCH);
        return 0;
    }
    if (!ValidateCertValidityWindow(leaf)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_CERT_HAS_EXPIRED);
        return 0;
    }
    if (!ValidateLeafHostnameOrIp(leaf, host)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_HOSTNAME_MISMATCH);
        return 0;
    }

    std::vector<std::vector<uint8_t>> chain_ders;
    chain_ders.reserve(4);
    std::vector<uint8_t> leaf_der;
    if (!SerializeDerCert(leaf, leaf_der)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
        return 0;
    }
    chain_ders.push_back(std::move(leaf_der));

    STACK_OF(X509)* untrusted = X509_STORE_CTX_get0_untrusted(store_ctx);
    if (untrusted) {
        const int count = sk_X509_num(untrusted);
        for (int i = 0; i < count && chain_ders.size() < kMaxTlsChainDepth; ++i) {
            X509* cert = sk_X509_value(untrusted, i);
            if (!cert) continue;
            std::vector<uint8_t> der;
            if (!SerializeDerCert(cert, der)) {
                X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
                return 0;
            }
            if (der == chain_ders.front()) {
                continue;
            }
            if (!ValidateCertValidityWindow(cert)) {
                X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_CERT_HAS_EXPIRED);
                return 0;
            }
            chain_ders.push_back(std::move(der));
        }
    }

    std::vector<const uint8_t*> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(chain_ders.size());
    lens.reserve(chain_ders.size());
    for (const auto& item : chain_ders) {
        ptrs.push_back(item.data());
        lens.push_back(item.size());
    }

    int32_t trusted = 0;
    try {
        trusted = verify_fn(host, ptrs.data(), lens.data(), chain_ders.size(), user_data);
    } catch (...) {
        trusted = 0;
    }
    if (trusted != 1) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
        return 0;
    }

    X509_STORE_CTX_set_error(store_ctx, X509_V_OK);
    return 1;
}

class AbiCallbackGate final {
public:
    class Ticket final {
    public:
        Ticket() = default;
        explicit Ticket(AbiCallbackGate* gate) : gate_(gate), previous_(current_) { current_ = this; }
        Ticket(Ticket&&) = delete;
        Ticket& operator=(Ticket&&) = delete;
        Ticket(const Ticket&) = delete;
        ~Ticket() {
            if (gate_) {
                current_ = previous_;
                gate_->Leave();
            }
        }
        explicit operator bool() const noexcept { return gate_ != nullptr; }

    private:
        friend class AbiCallbackGate;
        inline static thread_local Ticket* current_ = nullptr;
        Ticket* previous_ = nullptr;
        AbiCallbackGate* gate_ = nullptr;
    };

    Ticket TryEnter(std::uint64_t expected_epoch = 0, bool check_epoch = false) {
        std::lock_guard lock(mutex_);
        if (closed_) return {};
        if (check_epoch && wb_epoch_ != expected_epoch) return {};
        ++in_flight_;
        return Ticket(this);
    }

    std::uint64_t BeginWhiteboardEpoch() {
        std::lock_guard lock(mutex_);
        return ++wb_epoch_;
    }

    void CloseWhiteboardEpoch() {
        std::lock_guard lock(mutex_);
        ++wb_epoch_;
    }

    bool InCallbackOnThisThread() const {
        for (auto* ticket = Ticket::current_; ticket; ticket = ticket->previous_) {
            if (ticket->gate_ == this) return true;
        }
        return false;
    }

    void CloseAndDrain() {
        std::unique_lock lock(mutex_);
        closed_ = true;
        ++wb_epoch_;
        cv_.wait(lock, [this] { return in_flight_ == 0; });
    }

    void CloseWithoutDrain() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        ++wb_epoch_;
    }

private:
    void Leave() {
        std::lock_guard lock(mutex_);
        if (in_flight_ > 0) {
            --in_flight_;
        }
        cv_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    bool closed_ = false;
    std::uint64_t wb_epoch_ = 0;
    std::size_t in_flight_ = 0;
};

struct MediaTrackSubscription {
    livekit::Track::I420VideoFrameSubscription video_sub;
    livekit::Track::AudioFrameSubscription audio_sub;
};

struct RegisteredRpcBinding {
    cohavora_rpc_handler_fn handler = nullptr;
    void* user_data = nullptr;
};

struct ActiveTextReaderTask {
    std::shared_ptr<livekit::TextStreamReader> reader;
    std::thread thread;
};

struct RoomState final : public std::enable_shared_from_this<RoomState> {
    explicit RoomState(std::shared_ptr<livekit::KernelRuntime> lease)
        : runtime_lease(std::move(lease)),
          io_ctx(std::make_shared<asio::io_context>()),
          work_guard(asio::make_work_guard(*io_ctx)),
          gate(std::make_shared<AbiCallbackGate>()) {}

    void StartIoThread() {
        io_thread = std::thread([ctx = io_ctx] { ctx->run(); });
    }

    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<asio::io_context> io_ctx;
    asio::executor_work_guard<asio::io_context::executor_type> work_guard;
    std::thread io_thread;

    std::shared_ptr<livekit::Room> native_room;
    std::shared_ptr<livekit::RoomListener> room_listener;
    std::shared_ptr<AbiCallbackGate> gate;

    std::mutex state_mutex;
    bool destroyed = false;
    bool connect_in_flight = false;
    bool disconnect_in_flight = false;

    cohavora_room_callbacks room_callbacks{};

    std::mutex wb_mutex;
    std::shared_ptr<wb::SessionController> wb_controller;
    std::shared_ptr<wb::RoomWhiteboardListener> wb_listener;
    std::optional<asio::any_io_executor> wb_strand;
    std::string wb_document_id;
    std::string wb_local_identity;

    std::mutex media_mutex;
    cohavora_room_media_callbacks media_callbacks{};
    std::unordered_map<const livekit::Track*, MediaTrackSubscription> media_subs;

    std::mutex data_mutex;
    cohavora_room_data_callbacks data_callbacks{};
    std::vector<ActiveTextReaderTask> text_reader_tasks;

    std::mutex e2ee_mutex;
    cohavora_room_e2ee_callbacks e2ee_callbacks{};

    std::mutex rpc_mutex;
    std::unordered_map<std::string, RegisteredRpcBinding> registered_rpcs;
};

livekit::RpcHandler MakeRpcBridgeHandler(
    std::weak_ptr<RoomState> weak_state,
    std::string method_name,
    cohavora_rpc_handler_fn handler,
    void* user_data) {
    return [weak_state, method_name = std::move(method_name), handler, user_data](
               const livekit::RpcInvocationData& inv) -> asio::awaitable<std::string> {
        auto owner = weak_state.lock();
        if (!owner) {
            throw livekit::RpcError(livekit::RpcErrorCode::NETWORK_ERROR, "Room destroyed");
        }
        auto ticket = owner->gate->TryEnter();
        if (!ticket) {
            throw livekit::RpcError(livekit::RpcErrorCode::NETWORK_ERROR, "Room retired");
        }

        cohavora_rpc_invocation c_inv{};
        c_inv.struct_size = sizeof(c_inv);
        c_inv.request_id = inv.request_id.c_str();
        c_inv.caller_identity = inv.caller_identity.c_str();
        c_inv.method = method_name.c_str();
        c_inv.payload = inv.payload.data();
        c_inv.payload_len = inv.payload.size();
        const double clamped_ms = std::max(0.0, inv.response_timeout_sec * 1000.0);
        c_inv.response_timeout_ms = clamped_ms > static_cast<double>(UINT32_MAX)
            ? UINT32_MAX
            : static_cast<uint32_t>(clamped_ms);

        std::string payload_buf(kMaxRpcResponsePayloadBytes, '\0');
        std::string error_buf(512, '\0');
        cohavora_rpc_handler_result c_res{};
        c_res.rpc_error_code = 0;
        c_res.out_payload_buf = payload_buf.data();
        c_res.out_payload_cap = payload_buf.size();
        c_res.out_payload_len = 0;
        c_res.out_error_buf = error_buf.data();
        c_res.out_error_cap = error_buf.size();

        const cohavora_status status = handler(&c_inv, &c_res, user_data);
        if (status == COHAVORA_STATUS_OK && c_res.rpc_error_code == 0) {
            if (c_res.out_payload_len > payload_buf.size()) {
                throw livekit::RpcError(
                    livekit::RpcErrorCode::RESPONSE_PAYLOAD_TOO_LARGE,
                    "RPC handler output length exceeded capacity");
            }
            payload_buf.resize(c_res.out_payload_len);
            co_return payload_buf;
        }

        error_buf.resize(::strnlen(error_buf.data(), error_buf.size()));
        const std::string safe_err = error_buf.empty()
            ? std::string("RPC handler rejected call")
            : livekit::secure_log::SanitizeForOutput(error_buf);
        const auto code = c_res.rpc_error_code != 0
            ? static_cast<livekit::RpcErrorCode>(c_res.rpc_error_code)
            : livekit::RpcErrorCode::APPLICATION_ERROR;
        throw livekit::RpcError(code, safe_err);
    };
}

void BindPendingRpcsToLocalParticipant(
    RoomState& state,
    const std::shared_ptr<livekit::LocalParticipant>& local) {
    if (!local) return;
    std::vector<std::pair<std::string, RegisteredRpcBinding>> copy;
    {
        std::lock_guard lock(state.rpc_mutex);
        copy.reserve(state.registered_rpcs.size());
        for (const auto& [method, binding] : state.registered_rpcs) {
            copy.emplace_back(method, binding);
        }
    }
    std::weak_ptr<RoomState> weak_state = state.weak_from_this();
    for (const auto& [method, binding] : copy) {
        local->registerRpcMethod(
            method,
            MakeRpcBridgeHandler(weak_state, method, binding.handler, binding.user_data));
    }
}

void BindRemoteTrackSubscriptions(
    const std::shared_ptr<RoomState>& state,
    const std::shared_ptr<livekit::Track>& track,
    const std::shared_ptr<livekit::TrackPublication>& publication,
    const std::shared_ptr<livekit::RemoteParticipant>& participant);

void PruneFinishedReaderThreadsLocked(RoomState& state, std::vector<std::thread>& to_join) {
    for (auto it = state.text_reader_tasks.begin(); it != state.text_reader_tasks.end();) {
        if (it->reader && (it->reader->is_closed() || it->reader->is_failed())) {
            if (it->thread.joinable()) {
                to_join.push_back(std::move(it->thread));
            }
            it = state.text_reader_tasks.erase(it);
        } else {
            ++it;
        }
    }
}

class CAbiRoomListener final : public livekit::RoomListener {
public:
    explicit CAbiRoomListener(std::weak_ptr<RoomState> state) : state_(std::move(state)) {}

    void OnConnectionStateChanged(livekit::ConnectionState state) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        if (state == livekit::ConnectionState::Connected && owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_connection_state_changed;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(MapConnectionState(state), user_data);
        }
    }

    void OnConnected() override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        if (owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_connected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnDisconnected(livekit::RoomDisconnectReason reason, const std::string&) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        const auto cb = owner->room_callbacks.on_disconnected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            const char* detail = livekit::ToString(reason);
            cb(static_cast<int32_t>(reason), detail ? detail : "Unknown", user_data);
        }
    }

    void OnReconnecting() override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        const auto cb = owner->room_callbacks.on_reconnecting;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnReconnected() override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        if (owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_reconnected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnTrackSubscribed(
        std::shared_ptr<livekit::Track> track,
        std::shared_ptr<livekit::TrackPublication> publication,
        std::shared_ptr<livekit::RemoteParticipant> participant) override {
        auto owner = state_.lock();
        if (!owner || !track) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        BindRemoteTrackSubscriptions(owner, track, publication, participant);

        cohavora_room_media_callbacks cb{};
        {
            std::lock_guard lock(owner->media_mutex);
            cb = owner->media_callbacks;
        }
        if (cb.on_remote_track_subscribed) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            const std::string t_sid = publication ? publication->sid() : track->sid();
            cb.on_remote_track_subscribed(
                p_id.c_str(),
                t_sid.c_str(),
                MapTrackKind(track->kind()),
                MapTrackSource(track->source()),
                cb.user_data);
        }
    }

    void OnTrackUnsubscribed(
        std::shared_ptr<livekit::Track> track,
        std::shared_ptr<livekit::TrackPublication> publication,
        std::shared_ptr<livekit::RemoteParticipant> participant) override {
        auto owner = state_.lock();
        if (!owner || !track) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        MediaTrackSubscription removed;
        cohavora_room_media_callbacks cb{};
        {
            std::lock_guard lock(owner->media_mutex);
            cb = owner->media_callbacks;
            if (const auto it = owner->media_subs.find(track.get()); it != owner->media_subs.end()) {
                removed = std::move(it->second);
                owner->media_subs.erase(it);
            }
        }
        removed.video_sub.reset();
        removed.audio_sub.reset();

        if (cb.on_remote_track_unsubscribed) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            const std::string t_sid = publication ? publication->sid() : track->sid();
            cb.on_remote_track_unsubscribed(
                p_id.c_str(),
                t_sid.c_str(),
                MapTrackKind(track->kind()),
                cb.user_data);
        }
    }

    void OnDataReceived(
        const std::vector<uint8_t>& payload,
        std::shared_ptr<livekit::RemoteParticipant> participant,
        const std::string& topic) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        cohavora_room_data_callbacks cb{};
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
        }
        if (cb.on_data_received) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            cb.on_data_received(
                p_id.c_str(),
                topic.c_str(),
                payload.empty() ? nullptr : payload.data(),
                payload.size(),
                cb.user_data);
        }
    }

    void OnTextStreamOpened(
        std::shared_ptr<livekit::TextStreamReader> reader,
        std::shared_ptr<livekit::Participant> participant) override {
        auto owner = state_.lock();
        if (!owner || !reader) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        std::string p_id = participant ? participant->identity() : reader->info().sender_identity;
        std::string topic = reader->info().topic;
        std::string stream_id = reader->info().stream_id;
        std::vector<std::thread> completed_threads;
        {
            std::lock_guard lock(owner->data_mutex);
            if (!owner->data_callbacks.on_text_stream_received) {
                return;
            }
            PruneFinishedReaderThreadsLocked(*owner, completed_threads);
            std::weak_ptr<RoomState> weak_state = owner;
            owner->text_reader_tasks.push_back(ActiveTextReaderTask{
                reader,
                std::thread([weak_state, reader, p_id = std::move(p_id),
                             topic = std::move(topic), stream_id = std::move(stream_id)]() {
                    std::string text;
                    try {
                        text = reader->ReadAll();
                    } catch (...) {
                        // Cancellation and stream limits terminate only this reader.
                        return;
                    }
                    auto live_owner = weak_state.lock();
                    if (!live_owner) return;
                    auto inner_ticket = live_owner->gate->TryEnter();
                    if (!inner_ticket) return;
                    cohavora_room_data_callbacks cb{};
                    {
                        std::lock_guard lock(live_owner->data_mutex);
                        cb = live_owner->data_callbacks;
                    }
                    if (cb.on_text_stream_received) {
                        cb.on_text_stream_received(
                            p_id.c_str(),
                            topic.c_str(),
                            stream_id.c_str(),
                            text.data(),
                            text.size(),
                            cb.user_data);
                    }
                })});
        }
        for (auto& t : completed_threads) {
            if (t.joinable()) t.join();
        }
    }

    void OnDataTrackPublished(
        std::shared_ptr<livekit::RemoteParticipant> participant,
        std::shared_ptr<livekit::RemoteDataTrack> track) override {
        auto owner = state_.lock();
        if (!owner || !track) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_data_callbacks cb{};
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
        }
        if (cb.on_remote_data_track_published) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            cb.on_remote_data_track_published(
                p_id.c_str(),
                track->sid().c_str(),
                track->name().c_str(),
                track->uses_e2ee() ? 1 : 0,
                cb.user_data);
        }
    }

    void OnDataTrackUnpublished(
        std::shared_ptr<livekit::RemoteParticipant> participant,
        const std::string& sid) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_data_callbacks cb{};
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
        }
        if (cb.on_remote_data_track_unpublished) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            cb.on_remote_data_track_unpublished(
                p_id.c_str(),
                sid.c_str(),
                cb.user_data);
        }
    }

    void OnE2eeStateChanged(
        const std::string& participant_identity,
        const std::string& track_sid,
        livekit::EncryptionState state) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_e2ee_callbacks cb{};
        {
            std::lock_guard lock(owner->e2ee_mutex);
            cb = owner->e2ee_callbacks;
        }
        if (cb.on_e2ee_state_changed) {
            cb.on_e2ee_state_changed(
                participant_identity.c_str(),
                track_sid.c_str(),
                MapEncryptionState(state),
                cb.user_data);
        }
    }

private:
    std::weak_ptr<RoomState> state_;
};

void BindRemoteTrackSubscriptions(
    const std::shared_ptr<RoomState>& state,
    const std::shared_ptr<livekit::Track>& track,
    const std::shared_ptr<livekit::TrackPublication>& publication,
    const std::shared_ptr<livekit::RemoteParticipant>& participant) {
    if (!state || !track) return;
    const std::string p_id = participant ? participant->identity() : std::string{};
    const std::string t_sid = publication ? publication->sid() : track->sid();
    std::weak_ptr<RoomState> weak_state = state;

    MediaTrackSubscription sub;
    if (track->kind() == livekit::TrackKind::Video) {
        sub.video_sub = track->subscribeI420VideoFrames(
            [weak_state, p_id, t_sid](livekit::render::OwnedI420Frame::Ptr frame) {
                if (!frame) return;
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;

                cohavora_room_media_callbacks cb{};
                {
                    std::lock_guard lock(owner->media_mutex);
                    cb = owner->media_callbacks;
                }
                if (!cb.on_remote_video_frame) return;

                auto* handle = new cohavora_video_frame();
                handle->i420 = std::move(frame);
                cb.on_remote_video_frame(p_id.c_str(), t_sid.c_str(), handle, cb.user_data);
            });
    } else if (track->kind() == livekit::TrackKind::Audio) {
        sub.audio_sub = track->subscribeAudioFrames(
            [weak_state, p_id, t_sid](const livekit::AudioFrame& frame) {
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;

                cohavora_room_media_callbacks cb{};
                {
                    std::lock_guard lock(owner->media_mutex);
                    cb = owner->media_callbacks;
                }
                if (!cb.on_remote_audio_frame) return;

                cohavora_audio_frame_view view{};
                view.struct_size = sizeof(view);
                view.samples = frame.data().empty() ? nullptr : frame.data().data();
                view.samples_per_channel = static_cast<size_t>(frame.samplesPerChannel());
                view.sample_rate = frame.sampleRate();
                view.num_channels = frame.numChannels();
                cb.on_remote_audio_frame(p_id.c_str(), t_sid.c_str(), &view, cb.user_data);
            });
    } else {
        return;
    }

    MediaTrackSubscription previous;
    {
        std::lock_guard lock(state->media_mutex);
        if (auto it = state->media_subs.find(track.get()); it != state->media_subs.end()) {
            previous = std::move(it->second);
            it->second = std::move(sub);
        } else {
            state->media_subs.emplace(track.get(), std::move(sub));
        }
    }
    previous.video_sub.reset();
    previous.audio_sub.reset();
}

void EmitCompletion(
    const std::shared_ptr<AbiCallbackGate>& gate,
    cohavora_completion_fn cb,
    void* user_data,
    cohavora_status status,
    const char* safe_detail) {
    if (!cb || !gate) return;
    auto ticket = gate->TryEnter();
    if (!ticket) return;
    cb(status, safe_detail ? safe_detail : "", user_data);
}

void RetireWhiteboardOnState(RoomState& state) {
    std::shared_ptr<wb::SessionController> controller;
    std::shared_ptr<wb::RoomWhiteboardListener> listener;
    std::optional<asio::any_io_executor> strand;
    {
        std::lock_guard lock(state.wb_mutex);
        state.gate->CloseWhiteboardEpoch();
        controller = std::move(state.wb_controller);
        listener = std::move(state.wb_listener);
        strand = std::move(state.wb_strand);
    }

    if (state.native_room && listener) {
        state.native_room->RemoveListener(listener);
    }
    if (controller) {
        controller->Retire();
        const bool on_io_thread =
            state.io_thread.joinable() &&
            std::this_thread::get_id() == state.io_thread.get_id();
        if (strand && !on_io_thread) {
            std::promise<void> barrier;
            auto future = barrier.get_future();
            asio::post(*strand, [&] { barrier.set_value(); });
            future.wait();
        }
    }
}

void CloseAndCollectTextReaders(
    RoomState& state,
    std::vector<ActiveTextReaderTask>& tasks_out) {
    {
        std::lock_guard lock(state.data_mutex);
        tasks_out = std::move(state.text_reader_tasks);
        state.text_reader_tasks.clear();
        state.data_callbacks = {};
    }
    for (auto& task : tasks_out) {
        if (task.reader) {
            task.reader->OnStreamError("room_closed");
        }
    }
}

void TeardownRoomState(std::shared_ptr<RoomState> state, void (*closed)(void*), void* context) {
    if (!state) return;

    const bool on_io_thread =
        state->io_thread.joinable() &&
        std::this_thread::get_id() == state->io_thread.get_id();
    if (on_io_thread || state->gate->InCallbackOnThisThread()) {
        state->gate->CloseWithoutDrain();
        std::thread([s = std::move(state), closed, context]() mutable {
            TeardownRoomState(std::move(s), closed, context);
        }).detach();
        return;
    }

    state->gate->CloseAndDrain();

    std::vector<ActiveTextReaderTask> reader_tasks;
    CloseAndCollectTextReaders(*state, reader_tasks);
    for (auto& task : reader_tasks) {
        if (task.thread.joinable()) {
            task.thread.join();
        }
    }

    std::unordered_map<const livekit::Track*, MediaTrackSubscription> subs;
    {
        std::lock_guard lock(state->media_mutex);
        subs = std::move(state->media_subs);
        state->media_subs.clear();
        state->media_callbacks = {};
    }
    for (auto& [ptr, entry] : subs) {
        (void)ptr;
        entry.video_sub.reset();
        entry.audio_sub.reset();
    }
    subs.clear();

    {
        std::lock_guard lock(state->e2ee_mutex);
        state->e2ee_callbacks = {};
    }
    {
        std::lock_guard lock(state->rpc_mutex);
        state->registered_rpcs.clear();
    }

    RetireWhiteboardOnState(*state);
    if (state->native_room && state->room_listener) {
        state->native_room->RemoveListener(state->room_listener);
    }
    if (state->native_room) {
        state->native_room->Retire();
    }

    state->work_guard.reset();
    if (state->io_thread.joinable()) {
        state->io_thread.join();
    }

    state->room_listener.reset();
    state->native_room.reset();
    state->runtime_lease.reset();
    if (closed) closed(context);
}

bool ValidatePlaneView(
    const cohavora_video_plane_view& plane,
    uint32_t expected_rows,
    uint32_t expected_row_bytes) noexcept {
    if (!plane.data || expected_rows == 0 || expected_row_bytes == 0 ||
        plane.stride_bytes < expected_row_bytes) {
        return false;
    }
    const uint64_t span =
        static_cast<uint64_t>(expected_rows - 1) * plane.stride_bytes + expected_row_bytes;
    return static_cast<uint64_t>(plane.byte_count) >= span;
}

void CopyPlaneRows(
    uint8_t* dst,
    uint32_t dst_stride,
    const uint8_t* src,
    uint32_t src_stride,
    uint32_t rows,
    uint32_t row_bytes) noexcept {
    if (dst_stride == row_bytes && src_stride == row_bytes) {
        std::memcpy(dst, src, static_cast<size_t>(rows) * row_bytes);
        return;
    }
    for (uint32_t r = 0; r < rows; ++r) {
        std::memcpy(
            dst + static_cast<size_t>(r) * dst_stride,
            src + static_cast<size_t>(r) * src_stride,
            row_bytes);
    }
}

uint32_t SafePlaneSpan(uint32_t stride, uint32_t rows, uint32_t row_bytes) noexcept {
    if (rows == 0 || row_bytes == 0 || stride < row_bytes) return 0;
    const uint64_t span = static_cast<uint64_t>(rows - 1) * stride + row_bytes;
    return span > UINT32_MAX ? 0 : static_cast<uint32_t>(span);
}

bool ParseRotationDegrees(uint32_t degrees, livekit::VideoRotation& out) noexcept {
    switch (degrees) {
    case 0:
        out = livekit::VideoRotation::VIDEO_ROTATION_0;
        return true;
    case 90:
        out = livekit::VideoRotation::VIDEO_ROTATION_90;
        return true;
    case 180:
        out = livekit::VideoRotation::VIDEO_ROTATION_180;
        return true;
    case 270:
        out = livekit::VideoRotation::VIDEO_ROTATION_270;
        return true;
    default:
        return false;
    }
}

} // namespace

struct cohavora_kernel_runtime {
    std::shared_ptr<livekit::KernelRuntime> lease;
    std::shared_ptr<TlsCallbackState> tls_callback_state;

};

struct cohavora_room {
    std::shared_ptr<RoomState> state;
};

struct cohavora_video_source {
    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<livekit::VideoSource> source;
};

struct cohavora_audio_source {
    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<livekit::AudioSource> source;
};

struct cohavora_local_data_track {
    std::shared_ptr<livekit::LocalDataTrack> track;
};

uint32_t cohavora_kernel_abi_version(void) {
    return COHAVORA_KERNEL_C_ABI_VERSION;
}

const char* cohavora_kernel_abi_tag(void) {
    return COHAVORA_KERNEL_C_ABI_TAG;
}

cohavora_status cohavora_kernel_init(
    const cohavora_kernel_config* config,
    cohavora_kernel_runtime** out_runtime) {
    try {
        if (!out_runtime) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_runtime = nullptr;

        if (config && !HasValidStructSize(config)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        livekit::KernelRuntimeConfig runtime_cfg;
        std::shared_ptr<TlsCallbackState> callback_state;


        if (config) {
            runtime_cfg.initialize_webrtc = (config->disable_webrtc_init == 0);
            if (!IsNullOrEmpty(config->platform_identity.os) ||
                !IsNullOrEmpty(config->platform_identity.os_version) ||
                !IsNullOrEmpty(config->platform_identity.device_model)) {
                auto identity = livekit::DefaultClientPlatformIdentity();
                if (!IsNullOrEmpty(config->platform_identity.os)) {
                    identity.os = config->platform_identity.os;
                }
                if (!IsNullOrEmpty(config->platform_identity.os_version)) {
                    identity.os_version = config->platform_identity.os_version;
                }
                if (!IsNullOrEmpty(config->platform_identity.device_model)) {
                    identity.device_model = config->platform_identity.device_model;
                }
                runtime_cfg.platform_identity = std::move(identity);
            }

            const auto& tls = config->tls_trust;
            if (!IsDefaultZeroTlsConfig(tls)) {
                if (tls.struct_size != sizeof(cohavora_tls_trust_config)) {
                    return COHAVORA_STATUS_TLS_POLICY_INVALID;
                }
                if (tls.mode == COHAVORA_TLS_TRUST_SYSTEM_DEFAULT) {
                    // An empty policy selects the system trust store.
                } else if (tls.mode == COHAVORA_TLS_TRUST_PEM_BUNDLE) {
                    if (!tls.ca_pem || tls.ca_pem_len == 0) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    const std::string pem_copy(tls.ca_pem, tls.ca_pem_len);
                    auto parsed = ParsePemCertificates(pem_copy);
                    if (parsed.empty()) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    runtime_cfg.tls_trust_policy =
                        [pem_copy](asio::ssl::context& ssl_ctx) -> bool {
                        SSL_CTX* native = ssl_ctx.native_handle();
                        if (!native) return false;
                        auto certs = ParsePemCertificates(pem_copy);
                        if (certs.empty()) return false;
                        X509StorePtr store(X509_STORE_new(), X509_STORE_free);
                        if (!store) return false;
                        for (const auto& cert : certs) {
                            if (X509_STORE_add_cert(store.get(), cert.get()) != 1) {
                                return false;
                            }
                        }
                        SSL_CTX_set_cert_store(native, store.release());
                        ERR_clear_error();
                        return true;
                    };
                } else if (tls.mode == COHAVORA_TLS_TRUST_HOST_CALLBACK) {
                    if (!tls.verify_fn) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    callback_state = std::make_shared<TlsCallbackState>();
                    callback_state->verify_fn = tls.verify_fn;
                    callback_state->user_data = tls.verify_user_data;
                    runtime_cfg.tls_trust_policy =
                        [callback_state](asio::ssl::context& ssl_ctx) -> bool {
                        SSL_CTX* native = ssl_ctx.native_handle();
                        const int ex_idx = TlsCallbackStateExIndex();
                        if (!native || ex_idx < 0) return false;
                        auto* holder = new std::shared_ptr<TlsCallbackState>(callback_state);
                        if (SSL_CTX_set_ex_data(native, ex_idx, holder) != 1) {
                            delete holder;
                            return false;
                        }
                        SSL_CTX_set_cert_verify_callback(
                            native, &HostTlsCertVerifyCallback, callback_state.get());
                        return true;
                    };
                } else {
                    return COHAVORA_STATUS_TLS_POLICY_INVALID;
                }
            }
        }

        auto lease = livekit::KernelRuntime::Acquire(runtime_cfg);
        if (!lease) {
            if (callback_state) {
                callback_state->ShutdownAndDrain();
            }
            return COHAVORA_STATUS_INIT_FAILED;
        }

        auto handle = std::make_unique<cohavora_kernel_runtime>();
        handle->lease = std::move(lease);
        handle->tls_callback_state = std::move(callback_state);
        *out_runtime = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_kernel_shutdown(cohavora_kernel_runtime* runtime) {
    try {
        if (!runtime) return;
        std::unique_ptr<cohavora_kernel_runtime> owned(runtime);
        if (owned->tls_callback_state) {
            owned->tls_callback_state->ShutdownAndDrain();
            owned->tls_callback_state.reset();
        }
        owned->lease.reset();
    } catch (...) {
    }
}

int32_t cohavora_kernel_e2ee_backend_available(void) {
    return livekit::IsE2eeMediaBackendAvailable() ? 1 : 0;
}

cohavora_status cohavora_kernel_set_video_encoder_preference(const char* preference) {
    try {
        if (IsNullOrEmpty(preference)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string norm = NormalizeAsciiLower(preference);
        if (norm == "auto" || norm == "software") {
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
        }
        if (norm == "nvenc" || norm == "qsv") {
#if defined(_WIN32) || defined(__linux__)
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "amf") {
#if defined(_WIN32)
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "vaapi") {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "videotoolbox" || norm == "mediacodec") {
            return COHAVORA_STATUS_UNSUPPORTED;
        }
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_get_video_encoder_preference(char* out_buf, size_t out_cap) {
    try {
        if (!out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string pref = livekit::GetVideoEncoderPreference();
        if (pref.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, pref.c_str(), pref.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_create(
    cohavora_kernel_runtime* runtime,
    const cohavora_room_callbacks* callbacks,
    cohavora_room** out_room) {
    try {
        if (!runtime || !runtime->lease || !out_room) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_room = nullptr;

        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = std::make_shared<RoomState>(runtime->lease);
        if (callbacks) {
            state->room_callbacks = *callbacks;
        }
        state->native_room = livekit::Room::Create(state->io_ctx->get_executor());
        if (!state->native_room) {
            return COHAVORA_STATUS_INIT_FAILED;
        }
        state->room_listener = std::make_shared<CAbiRoomListener>(state);
        state->native_room->AddListener(state->room_listener);
        state->StartIoThread();

        auto room_handle = std::make_unique<cohavora_room>();
        room_handle->state = std::move(state);
        *out_room = room_handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_connect_async(
    cohavora_room* room,
    const cohavora_connect_options* options,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->url) || IsNullOrEmpty(options->token)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->connect_in_flight ||
                state->disconnect_in_flight || !state->native_room ||
                state->native_room->retired() ||
                state->native_room->connection_state() != livekit::ConnectionState::Disconnected) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            state->connect_in_flight = true;
        }

        livekit::SignalOptions sig_opts;
        sig_opts.tls_trust_policy = state->runtime_lease->tls_policy();
        sig_opts.auto_subscribe = (options->auto_subscribe != 0);
        sig_opts.allow_insecure_transport = (options->allow_insecure_transport != 0);
        sig_opts.create_webrtc_pc = (options->signaling_only == 0);
        if (options->connect_timeout_ms > 0) {
            sig_opts.connect_timeout = std::chrono::milliseconds(options->connect_timeout_ms);
        }

        std::string url(options->url);
        std::string token(options->token);
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, url = std::move(url), token = std::move(token),
             sig_opts = std::move(sig_opts), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;

                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "connected";
                try {
                    co_await owner->native_room->ConnectAsync(
                        std::move(url), std::move(token), std::move(sig_opts));
                } catch (...) {
                    auto mapped = MapConnectException(std::current_exception());
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                }

                {
                    std::lock_guard lock(owner->state_mutex);
                    owner->connect_in_flight = false;
                }

                if (final_status != COHAVORA_STATUS_OK) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        const auto on_err = owner->room_callbacks.on_error;
                        void* const err_user = owner->room_callbacks.user_data;
                        if (on_err) {
                            on_err(final_status, safe_detail.c_str(), err_user);
                        }
                    }
                }
                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_disconnect_async(
    cohavora_room* room,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight ||
                !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            state->disconnect_in_flight = true;
        }

        std::weak_ptr<RoomState> weak_state = state;
        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, on_complete, user_data]() -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;

                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "disconnected";
                try {
                    co_await owner->native_room->DisconnectAsync(
                        livekit::RoomDisconnectReason::UserLeave);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("room_disconnect");
                }

                {
                    std::lock_guard lock(owner->state_mutex);
                    owner->disconnect_in_flight = false;
                }

                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_connection_state cohavora_room_connection_state(const cohavora_room* room) {
    try {
        if (!room || !room->state || !room->state->native_room) {
            return COHAVORA_CONNECTION_DISCONNECTED;
        }
        return MapConnectionState(room->state->native_room->connection_state());
    } catch (...) {
        return COHAVORA_CONNECTION_DISCONNECTED;
    }
}

void cohavora_room_destroy(cohavora_room* room) {
    cohavora_room_destroy_with_completion(room, nullptr, nullptr);
}

void cohavora_room_destroy_with_completion(cohavora_room* room, void (*closed)(void*), void* context) {
    try {
        if (!room) return;
        std::unique_ptr<cohavora_room> owned(room);
        auto state = owned->state;
        if (!state) return;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) return;
            state->destroyed = true;
        }
        TeardownRoomState(std::move(state), closed, context);
    } catch (...) {
    }
}

cohavora_status cohavora_whiteboard_derive_document_id(
    const char* meeting_id,
    const char* room_sid,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!meeting_id || !room_sid || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string doc_id = wb::deriveDocumentId(meeting_id, room_sid);
        if (doc_id.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, doc_id.c_str(), doc_id.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_configure(
    cohavora_room* room,
    const cohavora_whiteboard_config* config,
    const cohavora_whiteboard_callbacks* callbacks) {
    try {
        if (!room || !room->state || !HasValidStructSize(config) ||
            IsNullOrEmpty(config->document_id) ||
            IsNullOrEmpty(config->local_identity) ||
            IsNullOrEmpty(config->authority_identity)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        wb::SessionConfig session_cfg;
        session_cfg.documentId = config->document_id;
        session_cfg.localIdentity = config->local_identity;
        session_cfg.authorityIdentity = config->authority_identity;
        if (config->tick_interval_ms > 0) {
            session_cfg.tickInterval = std::chrono::milliseconds(config->tick_interval_ms);
        }

        const auto cb = callbacks ? *callbacks : cohavora_whiteboard_callbacks{};
        // Serialize epoch changes and the corresponding posts to the controller strand.
        std::lock_guard lock(state->wb_mutex);
        const auto wb_epoch = state->gate->BeginWhiteboardEpoch();
        if (!state->wb_controller || state->wb_controller->retired() ||
            state->wb_document_id != session_cfg.documentId ||
            state->wb_local_identity != session_cfg.localIdentity) {
            if (state->wb_listener) state->native_room->RemoveListener(state->wb_listener);
            if (state->wb_controller) state->wb_controller->Retire();
            state->wb_strand = asio::make_strand(*state->io_ctx);
            state->wb_controller = std::make_shared<wb::SessionController>(*state->wb_strand);
            state->wb_listener = std::make_shared<wb::RoomWhiteboardListener>(state->wb_controller);
            state->native_room->AddListener(state->wb_listener);
        }
        state->wb_document_id = session_cfg.documentId;
        state->wb_local_identity = session_cfg.localIdentity;
        const std::string doc_id_copy = session_cfg.documentId;
        std::weak_ptr<RoomState> weak_state = state;

        state->wb_controller->ConfigureForRoom(
            std::move(session_cfg),
            state->native_room,
            [weak_state, wb_epoch, doc_id_copy, cb](wb::Projection projection) {
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter(wb_epoch, true);
                if (!ticket) return;

                if (!cb.on_projection) return;

                std::string active_page_id;
                std::uint64_t active_page_epoch = 0;
                std::uint64_t interaction_epoch = 0;
                if (!projection.snapshot.empty()) {
                    if (auto doc = wb::Document::fromJson(projection.snapshot)) {
                        const auto ctx = doc->context();
                        active_page_id = ctx.pageId;
                        active_page_epoch = ctx.pageEpoch;
                        interaction_epoch = ctx.interactionEpoch;
                    }
                }

                cohavora_whiteboard_projection c_proj{};
                c_proj.struct_size = sizeof(c_proj);
                c_proj.sequence = projection.sequence;
                c_proj.state = static_cast<int32_t>(MapWhiteboardState(projection.state));
                c_proj.can_edit = projection.canEdit ? 1 : 0;
                c_proj.can_admin = projection.canAdmin ? 1 : 0;
                c_proj.has_content = projection.hasContent ? 1 : 0;
                c_proj.document_id = doc_id_copy.c_str();
                c_proj.local_identity = projection.localIdentity.c_str();
                c_proj.authority_identity = projection.authorityIdentity.c_str();
                c_proj.active_page_id = active_page_id.c_str();
                c_proj.active_page_epoch = active_page_epoch;
                c_proj.interaction_epoch = interaction_epoch;
                c_proj.snapshot_json = projection.snapshot.c_str();
                c_proj.snapshot_json_len = projection.snapshot.size();
                cb.on_projection(&c_proj, cb.user_data);
            },
            [weak_state, wb_epoch, cb](const std::string& command_id) {
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter(wb_epoch, true);
                if (!ticket) return;

                if (cb.on_command_rejected) {
                    cb.on_command_rejected(command_id.c_str(), cb.user_data);
                }
            });

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_submit_stroke(
    cohavora_room* room,
    const cohavora_whiteboard_stroke* stroke) {
    try {
        if (!room || !room->state || !HasValidStructSize(stroke) ||
            IsNullOrEmpty(stroke->command_id) ||
            IsNullOrEmpty(stroke->object_id) ||
            IsNullOrEmpty(stroke->page_id) ||
            !stroke->points || stroke->point_count == 0 ||
            stroke->point_count > wb::Document::MaxStrokePoints) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (stroke->width < 0.0 || !std::isfinite(stroke->width)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        std::shared_ptr<wb::SessionController> controller;
        std::string document_id;
        std::string local_identity;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        {
            std::lock_guard lock(room->state->wb_mutex);
            controller = room->state->wb_controller;
            document_id = room->state->wb_document_id;
            local_identity = room->state->wb_local_identity;
        }
        if (!controller || controller->retired() || document_id.empty() || local_identity.empty()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        wb::Command cmd;
        cmd.id = stroke->command_id;
        cmd.actor = local_identity;
        cmd.context.documentId = std::move(document_id);
        cmd.context.pageId = stroke->page_id;
        cmd.context.pageEpoch = stroke->page_epoch;
        cmd.context.interactionEpoch = stroke->interaction_epoch;
        cmd.kind = wb::CommandKind::Add;
        cmd.object.id = stroke->object_id;
        cmd.object.author = std::move(local_identity);
        cmd.object.kind = wb::ObjectKind::Pen;
        cmd.object.color = stroke->color_argb & UINT32_C(0x00ffffff);
        cmd.object.width = (stroke->width > 0.0) ? stroke->width : 4.0;
        cmd.object.points.reserve(stroke->point_count);
        for (size_t i = 0; i < stroke->point_count; ++i) {
            const auto& pt = stroke->points[i];
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            cmd.object.points.push_back(wb::Point{pt.x, pt.y});
        }

        controller->Propose(std::move(cmd));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_room_whiteboard_retire(cohavora_room* room) {
    try {
        if (!room || !room->state) return;
        RetireWhiteboardOnState(*room->state);
    } catch (...) {
    }
}

cohavora_status cohavora_video_frame_get_view(
    const cohavora_video_frame* frame,
    cohavora_video_frame_view* out_view) {
    try {
        if (!frame || !frame->i420 || !out_view) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (out_view->struct_size != sizeof(cohavora_video_frame_view)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto& src = *frame->i420;
        std::memset(out_view, 0, sizeof(*out_view));
        out_view->struct_size = sizeof(*out_view);
        out_view->pixel_format = COHAVORA_PIXEL_FORMAT_I420;
        out_view->width = static_cast<uint32_t>(src.width());
        out_view->height = static_cast<uint32_t>(src.height());
        out_view->rotation_degrees = static_cast<uint32_t>(src.rotation());
        out_view->plane_count = 3;
        out_view->color_matrix = static_cast<uint32_t>(src.color_space().matrix);
        out_view->color_range = static_cast<uint32_t>(src.color_space().range);
        out_view->timestamp_us = src.timestamp_us();

        const uint32_t cw = static_cast<uint32_t>(src.chroma_width());
        const uint32_t ch = static_cast<uint32_t>(src.chroma_height());
        out_view->planes[0] = {
            src.data_y(),
            static_cast<uint32_t>(src.stride_y()),
            out_view->width,
            out_view->height,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_y()), out_view->height, out_view->width)};
        out_view->planes[1] = {
            src.data_u(),
            static_cast<uint32_t>(src.stride_u()),
            cw,
            ch,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_u()), ch, cw)};
        out_view->planes[2] = {
            src.data_v(),
            static_cast<uint32_t>(src.stride_v()),
            cw,
            ch,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_v()), ch, cw)};
        out_view->has_native_descriptor = frame->has_native ? 1 : 0;
        if (frame->has_native) {
            out_view->native_descriptor = frame->native_desc;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_video_frame* cohavora_video_frame_retain(cohavora_video_frame* frame) {
    if (frame) {
        frame->ref_count.fetch_add(1, std::memory_order_relaxed);
    }
    return frame;
}

void cohavora_video_frame_release(cohavora_video_frame* frame) {
    cohavora_video_frame_release_with_sync(frame, nullptr);
}

void cohavora_video_frame_release_with_sync(
    cohavora_video_frame* frame,
    const lk_native_sync_token* retirement_sync) {
    try {
        if (!frame) return;
        const uint32_t prev = frame->ref_count.fetch_sub(1, std::memory_order_acq_rel);
        if (prev == 1) {
            if (frame->has_native && frame->native_desc.release_fn) {
                frame->native_desc.release_fn(
                    frame->native_desc.release_owner, retirement_sync);
            }
            delete frame;
        }
    } catch (...) {
    }
}

cohavora_status cohavora_video_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t width,
    int32_t height,
    cohavora_video_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !out_source || width <= 0 || height <= 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;
        auto handle = std::make_unique<cohavora_video_source>();
        handle->runtime_lease = runtime->lease;
        handle->source = std::make_shared<livekit::VideoSource>(width, height);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_source_push_frame(
    cohavora_video_source* source,
    const cohavora_video_frame_view* frame) {
    try {
        if (!source || !source->source || !HasValidStructSize(frame) ||
            frame->width == 0 || frame->height == 0 ||
            frame->width > static_cast<uint32_t>((std::numeric_limits<int>::max)()) ||
            frame->height > static_cast<uint32_t>((std::numeric_limits<int>::max)())) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::VideoRotation rot = livekit::VideoRotation::VIDEO_ROTATION_0;
        if (!ParseRotationDegrees(frame->rotation_degrees, rot)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        const int w = static_cast<int>(frame->width);
        const int h = static_cast<int>(frame->height);
        const uint32_t cw = (frame->width + 1u) / 2u;
        const uint32_t ch = (frame->height + 1u) / 2u;

        livekit::VideoFrame out;
        if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_I420) {
            if (frame->plane_count != 3 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width) ||
                !ValidatePlaneView(frame->planes[1], ch, cw) ||
                !ValidatePlaneView(frame->planes[2], ch, cw)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            out = livekit::VideoFrame::createUninit(w, h, livekit::VideoBufferType::I420);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.size() != 3) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[1].data_ptr), dp[1].stride,
                          frame->planes[1].data, frame->planes[1].stride_bytes, ch, cw);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[2].data_ptr), dp[2].stride,
                          frame->planes[2].data, frame->planes[2].stride_bytes, ch, cw);
        } else if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_NV12) {
            if (frame->plane_count != 2 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width) ||
                !ValidatePlaneView(frame->planes[1], ch, cw * 2u)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            out = livekit::VideoFrame::createUninit(w, h, livekit::VideoBufferType::NV12);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.size() != 2) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[1].data_ptr), dp[1].stride,
                          frame->planes[1].data, frame->planes[1].stride_bytes, ch, cw * 2u);
        } else if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_RGBA ||
                   frame->pixel_format == COHAVORA_PIXEL_FORMAT_BGRA) {
            if (frame->width > UINT32_MAX / 4u || frame->plane_count != 1 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width * 4u)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            const auto vtype = frame->pixel_format == COHAVORA_PIXEL_FORMAT_RGBA
                ? livekit::VideoBufferType::RGBA
                : livekit::VideoBufferType::BGRA;
            out = livekit::VideoFrame::createUninit(w, h, vtype);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.empty()) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width * 4u);
        } else {
            return COHAVORA_STATUS_UNSUPPORTED;
        }

        livekit::VideoCaptureOptions opts{};
        opts.timestamp_us = frame->timestamp_us;
        opts.rotation = rot;
        source->source->captureFrame(out, opts);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_video_source_destroy(cohavora_video_source* source) {
    delete source;
}

cohavora_status cohavora_audio_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t sample_rate,
    int32_t num_channels,
    int32_t queue_size_ms,
    cohavora_audio_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !out_source ||
            sample_rate <= 0 || num_channels <= 0 || queue_size_ms < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;
        auto handle = std::make_unique<cohavora_audio_source>();
        handle->runtime_lease = runtime->lease;
        handle->source = std::make_shared<livekit::AudioSource>(
            sample_rate, num_channels, queue_size_ms);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_audio_source_push_pcm(
    cohavora_audio_source* source,
    const cohavora_audio_frame_view* frame,
    int32_t timeout_ms) {
    try {
        if (!source || !source->source || !HasValidStructSize(frame) ||
            !frame->samples || frame->samples_per_channel == 0 ||
            frame->sample_rate <= 0 || frame->num_channels <= 0 ||
            frame->samples_per_channel > static_cast<size_t>((std::numeric_limits<int>::max)())) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const size_t ch = static_cast<size_t>(frame->num_channels);
        if (frame->samples_per_channel > (std::numeric_limits<size_t>::max)() / ch) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const size_t total = frame->samples_per_channel * ch;
        std::vector<int16_t> copy(frame->samples, frame->samples + total);
        livekit::AudioFrame af(
            std::move(copy),
            frame->sample_rate,
            frame->num_channels,
            static_cast<int>(frame->samples_per_channel));
        source->source->captureFrame(af, timeout_ms);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_audio_source_destroy(cohavora_audio_source* source) {
    delete source;
}

cohavora_status cohavora_room_set_media_callbacks(
    cohavora_room* room,
    const cohavora_room_media_callbacks* callbacks) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::lock_guard media_lock(room->state->media_mutex);
        room->state->media_callbacks = callbacks ? *callbacks : cohavora_room_media_callbacks{};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_video_track_async(
    cohavora_room* room,
    cohavora_video_source* source,
    const cohavora_video_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !source || !source->source || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->track_name)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_src = ParseTrackSource(options->source);
        if (!parsed_src || (*parsed_src != livekit::TrackSource::Camera &&
                            *parsed_src != livekit::TrackSource::ScreenShareVideo &&
                            *parsed_src != livekit::TrackSource::Unknown)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::VideoPublishOptions vopts{};
        vopts.source = *parsed_src == livekit::TrackSource::Unknown
            ? livekit::TrackSource::Camera
            : *parsed_src;
        vopts.simulcast = (options->simulcast != 0);
        if (!IsNullOrEmpty(options->video_codec)) {
            vopts.video_codec = options->video_codec;
        }
        std::string track_name(options->track_name);
        auto src_sp = source->source;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, src_sp = std::move(src_sp), track_name = std::move(track_name),
             vopts = std::move(vopts), on_complete, user_data]() mutable -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string sid;
                std::string safe_detail = "published";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto track = livekit::LocalVideoTrack::createLocalVideoTrack(
                            track_name, src_sp, vopts.source, vopts);
                        auto pub = co_await local->PublishTrackAsync(std::move(track));
                        sid = pub ? pub->sid() : "";
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_video");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, sid.c_str(), safe_detail.c_str(), user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_audio_track_async(
    cohavora_room* room,
    cohavora_audio_source* source,
    const cohavora_audio_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !source || !source->source || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->track_name) || options->max_bitrate_bps < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_src = ParseTrackSource(options->source);
        if (!parsed_src || (*parsed_src != livekit::TrackSource::Microphone &&
                            *parsed_src != livekit::TrackSource::ScreenShareAudio &&
                            *parsed_src != livekit::TrackSource::Unknown)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::AudioPublishPolicy policy{};
        if (!IsNullOrEmpty(options->codec)) {
            policy.codec = options->codec;
        }
        policy.max_bitrate_bps = options->max_bitrate_bps;
        policy.dtx = (options->dtx != 0);
        policy.red = (options->red != 0);
        const auto resolved_src = *parsed_src == livekit::TrackSource::Unknown
            ? livekit::TrackSource::Microphone
            : *parsed_src;
        std::string track_name(options->track_name);
        auto src_sp = source->source;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, src_sp = std::move(src_sp), track_name = std::move(track_name),
             policy = std::move(policy), resolved_src, on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string sid;
                std::string safe_detail = "published";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto track = livekit::LocalAudioTrack::createLocalAudioTrack(
                            track_name, src_sp, policy);
                        if (track) {
                            track->set_source(resolved_src);
                        }
                        auto pub = co_await local->PublishTrackAsync(std::move(track));
                        sid = pub ? pub->sid() : "";
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_audio");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, sid.c_str(), safe_detail.c_str(), user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_unpublish_track_async(
    cohavora_room* room,
    const char* track_sid,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(track_sid)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::string sid_copy(track_sid);
        std::weak_ptr<RoomState> weak_state = state;
        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, sid_copy = std::move(sid_copy), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "unpublished";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        co_await local->UnpublishTrackAsync(std::move(sid_copy));
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("unpublish_track");
                }
                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_data_callbacks(
    cohavora_room* room,
    const cohavora_room_data_callbacks* callbacks) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::lock_guard data_lock(room->state->data_mutex);
        room->state->data_callbacks = callbacks ? *callbacks : cohavora_room_data_callbacks{};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_data(
    cohavora_room* room,
    const cohavora_data_publish_options* options,
    const uint8_t* payload,
    size_t payload_len) {
    try {
        if (!room || !room->state || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (options && !HasValidStructSize(options)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed || !room->state->native_room ||
            room->state->native_room->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        bool reliable = true;
        std::string topic;
        std::vector<std::string> destinations;
        if (options) {
            reliable = (options->reliable != 0);
            if (options->topic) topic = options->topic;
            if (options->destination_count > 0) {
                if (!options->destination_identities) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                destinations.reserve(options->destination_count);
                for (size_t i = 0; i < options->destination_count; ++i) {
                    if (IsNullOrEmpty(options->destination_identities[i])) {
                        return COHAVORA_STATUS_INVALID_ARGUMENT;
                    }
                    destinations.emplace_back(options->destination_identities[i]);
                }
            }
        }
        std::vector<uint8_t> buf;
        if (payload_len > 0) {
            buf.assign(payload, payload + payload_len);
        }
        const bool ok = room->state->native_room->PublishData(
            buf, reliable, destinations, topic);
        return ok ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_send_text(
    cohavora_room* room,
    const char* topic,
    const char* text,
    size_t text_len) {
    try {
        if (!room || !room->state || (text_len > 0 && !text)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            local = state->native_room->local_participant();
        }
        if (!local) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const std::string topic_str = topic ? std::string(topic) : std::string{};
        const std::string text_str = text_len > 0 ? std::string(text, text_len) : std::string{};
        try {
            (void)local->SendText(text_str, topic_str);
            return COHAVORA_STATUS_OK;
        } catch (const livekit::OperationError& err) {
            return MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR).first;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_data_track_async(
    cohavora_room* room,
    const cohavora_data_track_publish_options* options,
    cohavora_data_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->name)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::DataTrackPublishOptions pub_opts;
        pub_opts.name = options->name;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, pub_opts = std::move(pub_opts), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "published";
                cohavora_local_data_track* out_handle = nullptr;
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto res = co_await local->PublishDataTrackAsync(std::move(pub_opts));
                        if (res.ok()) {
                            auto holder = std::make_unique<cohavora_local_data_track>();
                            holder->track = std::move(res.value());
                            out_handle = holder.release();
                        } else {
                            final_status = MapPublishDataTrackError(res.error().code);
                            safe_detail = livekit::secure_log::SanitizeForOutput(res.error().message);
                        }
                    }
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_data_track");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, out_handle, safe_detail.c_str(), user_data);
                    } else {
                        delete out_handle;
                    }
                } else {
                    delete out_handle;
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_data_track_try_push(
    cohavora_local_data_track* track,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t has_user_timestamp,
    uint64_t user_timestamp) {
    try {
        if (!track || !track->track || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::optional<uint64_t> ts = has_user_timestamp
            ? std::optional<uint64_t>(user_timestamp)
            : std::nullopt;
        const auto res = track->track->TryPush(payload, payload_len, ts);
        return res.ok() ? COHAVORA_STATUS_OK : MapTryPushError(res.error().code);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_data_track_sid(
    const cohavora_local_data_track* track,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!track || !track->track || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string sid = track->track->sid();
        if (sid.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, sid.c_str(), sid.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_data_track_unpublish(cohavora_local_data_track* track) {
    try {
        if (track && track->track) {
            track->track->UnpublishDataTrack();
        }
    } catch (...) {
    }
}

void cohavora_data_track_destroy(cohavora_local_data_track* track) {
    delete track;
}

cohavora_status cohavora_room_register_rpc_method(
    cohavora_room* room,
    const char* method_name,
    cohavora_rpc_handler_fn handler,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(method_name) || !handler) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            local = state->native_room->local_participant();
        }
        std::string method(method_name);
        {
            std::lock_guard rpc_lock(state->rpc_mutex);
            state->registered_rpcs[method] = RegisteredRpcBinding{handler, user_data};
        }
        if (local) {
            local->registerRpcMethod(
                method, MakeRpcBridgeHandler(state, method, handler, user_data));
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_unregister_rpc_method(
    cohavora_room* room,
    const char* method_name) {
    try {
        if (!room || !room->state || IsNullOrEmpty(method_name)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            if (state->native_room) {
                local = state->native_room->local_participant();
            }
        }
        std::string method(method_name);
        {
            std::lock_guard rpc_lock(state->rpc_mutex);
            state->registered_rpcs.erase(method);
        }
        if (local) {
            local->unregisterRpcMethod(method);
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_perform_rpc_async(
    cohavora_room* room,
    const char* destination_identity,
    const char* method_name,
    const char* payload,
    size_t payload_len,
    uint32_t timeout_ms,
    cohavora_rpc_response_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(destination_identity) ||
            IsNullOrEmpty(method_name) || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::string dest(destination_identity);
        std::string method(method_name);
        std::string body = payload_len > 0 ? std::string(payload, payload_len) : std::string{};
        const double timeout_sec = timeout_ms > 0 ? static_cast<double>(timeout_ms) / 1000.0 : 15.0;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, dest = std::move(dest), method = std::move(method),
             body = std::move(body), timeout_sec, on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                int32_t rpc_err_code = 0;
                std::string resp_payload;
                std::string safe_detail = "ok";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        resp_payload = co_await local->performRpc(dest, method, body, timeout_sec);
                    }
                } catch (const livekit::RpcError& err) {
                    rpc_err_code = static_cast<int32_t>(err.code());
                    final_status = (err.code() == livekit::RpcErrorCode::TIMEOUT ||
                                    err.code() == livekit::RpcErrorCode::CONNECTION_TIMEOUT)
                        ? COHAVORA_STATUS_TIMEOUT
                        : COHAVORA_STATUS_RPC_ERROR;
                    safe_detail = livekit::secure_log::SanitizeForOutput(err.message());
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("perform_rpc");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(
                            final_status,
                            rpc_err_code,
                            resp_payload.data(),
                            resp_payload.size(),
                            safe_detail.c_str(),
                            user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_e2ee_callbacks(
    cohavora_room* room,
    const cohavora_room_e2ee_callbacks* callbacks) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::lock_guard e2ee_lock(room->state->e2ee_mutex);
        room->state->e2ee_callbacks = callbacks ? *callbacks : cohavora_room_e2ee_callbacks{};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_enable(
    cohavora_room* room,
    const cohavora_e2ee_options* options) {
    try {
        if (!room || !room->state || !HasValidStructSize(options) ||
            (options->shared_key_len > 0 && !options->shared_key)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto enc_type = ParseEncryptionType(options->encryption_type);
        if (!enc_type) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (!livekit::IsE2eeMediaBackendAvailable() &&
            *enc_type != livekit::EncryptionType::NONE) {
            return COHAVORA_STATUS_E2EE_UNAVAILABLE;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        livekit::KeyProviderOptions kp_opts;
        kp_opts.shared_key = (options->shared_key_mode != 0);
        if (options->key_ring_size > 0) {
            kp_opts.key_ring_size = options->key_ring_size;
        }
        if (options->key_index < 0 || options->key_index >= kp_opts.key_ring_size) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto kp = std::make_shared<livekit::KeyProvider>(kp_opts);
        if (options->shared_key && options->shared_key_len > 0) {
            std::vector<uint8_t> key(
                options->shared_key, options->shared_key + options->shared_key_len);
            kp->SetSharedKey(key, options->key_index);
        }

        livekit::E2eeOptions e2ee_opts;
        e2ee_opts.encryption_type = *enc_type;
        e2ee_opts.key_provider = std::move(kp);
        e2ee_opts.data_packet_key_index = options->key_index;
        e2ee_opts.media_key_index = options->key_index;

        try {
            state->native_room->EnableE2ee(e2ee_opts);
            return COHAVORA_STATUS_OK;
        } catch (const livekit::OperationError& err) {
            return MapOperationError(err, COHAVORA_STATUS_E2EE_FAILED).first;
        } catch (const std::logic_error&) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_set_shared_key(
    cohavora_room* room,
    const uint8_t* key,
    size_t key_len,
    int32_t key_index) {
    try {
        if (!room || !room->state || (key_len > 0 && !key) || key_index < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            mgr = state->native_room->e2ee_manager();
        }
        if (!mgr || !mgr->key_provider()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::vector<uint8_t> key_vec;
        if (key_len > 0) {
            key_vec.assign(key, key + key_len);
        }
        try {
            mgr->SetSharedKey(key_vec, key_index);
            return COHAVORA_STATUS_OK;
        } catch (const std::exception&) {
            return COHAVORA_STATUS_E2EE_FAILED;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_ratchet_shared_key(
    cohavora_room* room,
    int32_t key_index,
    uint8_t* out_key_buf,
    size_t out_key_cap,
    size_t* out_key_len) {
    try {
        if (!room || !room->state || key_index < 0 ||
            (out_key_buf && out_key_cap == 0)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            mgr = state->native_room->e2ee_manager();
        }
        if (!mgr || !mgr->key_provider()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (out_key_buf && out_key_cap < 32) {
            if (out_key_len) *out_key_len = 32;
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        const auto derived = mgr->RatchetSharedKey(key_index);
        if (derived.empty()) {
            return COHAVORA_STATUS_E2EE_FAILED;
        }
        if (out_key_len) {
            *out_key_len = derived.size();
        }
        if (out_key_buf) {
            if (out_key_cap < derived.size()) {
                return COHAVORA_STATUS_BUFFER_TOO_SMALL;
            }
            std::memcpy(out_key_buf, derived.data(), derived.size());
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_get_status(
    cohavora_room* room,
    cohavora_e2ee_status* out_status) {
    try {
        if (!room || !room->state || !HasValidStructSize(out_status)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::Room> native_room;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = state->native_room;
            mgr = native_room->e2ee_manager();
        }
        std::memset(out_status, 0, sizeof(*out_status));
        out_status->struct_size = sizeof(*out_status);
        out_status->backend_available = livekit::IsE2eeMediaBackendAvailable() ? 1 : 0;
        if (!mgr) {
            out_status->enabled = 0;
            out_status->encryption_type = COHAVORA_E2EE_ENCRYPTION_NONE;
            return COHAVORA_STATUS_OK;
        }

        const auto dp_state = mgr->data_packet_state();
        out_status->enabled = mgr->enabled() ? 1 : 0;
        out_status->encryption_type = MapEncryptionType(mgr->encryption_type());
        out_status->policy_revision = dp_state.policy_revision;
        if (auto kp = mgr->key_provider()) {
            if (auto epoch = kp->MediaInstallEpoch()) {
                out_status->install_epoch = epoch->load(std::memory_order_acquire);
            }
        }
        const auto obs_list = mgr->media_observations();
        uint64_t latest_gen = 0;
        for (const auto& obs : obs_list) {
            if (obs && !obs->retired.load(std::memory_order_acquire) &&
                obs->generation > latest_gen) {
                latest_gen = obs->generation;
            }
        }
        if (latest_gen != 0) {
            const auto media_status = mgr->ReadMediaStatus(latest_gen);
            out_status->active_track_count = static_cast<uint32_t>(media_status.tracks.size());
            uint32_t protected_count = 0;
            for (const auto& t : media_status.tracks) {
                if (t.protected_after_current_install) {
                    ++protected_count;
                }
            }
            out_status->protected_track_count = protected_count;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

namespace livekit::c_abi_internal_test {
TlsTrustPolicyFn RuntimeTrust(cohavora_kernel_runtime* runtime) { return runtime->lease->tls_policy(); }

std::shared_ptr<livekit::Room> GetNativeRoom(cohavora_room* room) {
    return (room && room->state) ? room->state->native_room : nullptr;
}

std::shared_ptr<livekit::RoomListener> GetRoomListener(cohavora_room* room) {
    return (room && room->state) ? room->state->room_listener : nullptr;
}

} // namespace livekit::c_abi_internal_test
