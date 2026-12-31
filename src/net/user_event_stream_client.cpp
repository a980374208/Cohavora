// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/net/user_event_stream_client.h"
#include "src/core/auth_request_policy.h"
#include "src/core/net_protocol/service_endpoint_policy.h"
#include "src/core/net_protocol/user_event_stream_protocol.h"

#include "src/core/session_shutdown_service.h"
#include "src/core/user_event_retry_policy.h"
#include "src/core/wire_compatibility.h"
#include "src/net/session_manager.h"
#include "src/signal/websocket_client.h"
#include "src/telemetry/log_redaction.h"
#include "src/telemetry/perf_probe_control.h"
#include "src/telemetry/safe_spawn.h"
#include "src/telemetry/thread_role_metrics.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>

#include <asio.hpp>
#include <asio/ssl.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <random>
#include <thread>

namespace OpenMeeting {
namespace {

constexpr uint16_t kWsCloseCodeSessionKicked = 4001;
constexpr auto kWsConnectTimeout = std::chrono::milliseconds(10000);
constexpr auto kHeartbeatInterval = std::chrono::seconds(20);

void maybeRegisterNetworkIoThreadRole() noexcept {
    if (livekit::telemetry::PerfProbeControl::Global().enabled()) {
        livekit::telemetry::EnsureCurrentThreadRoleRegistered(
            livekit::telemetry::ThreadRole::NetworkIo);
    }
}

qint64 readFrameInt64(const QJsonObject &obj, const QString &key) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) return 0;
    if (v.isString()) {
        bool ok = false;
        const qint64 n = v.toString().toLongLong(&ok);
        return ok ? n : 0;
    }
    return static_cast<qint64>(v.toDouble(0.0));
}

bool isSessionContractEventType(const QString &type) {
    return type == QStringLiteral("session.kicked") ||
           type == QStringLiteral("session.devices_changed");
}

bool hasD3SessionVersionOrCapabilityKeys(const cohavora::wire::Json &obj) {
    return obj.contains("major") || obj.contains("minor") ||
           obj.contains("capabilities") || obj.contains("requiredCapabilities");
}

bool hasD3SessionVersionOrCapabilityKeysQJson(const QJsonObject &obj) {
    return obj.contains(QStringLiteral("major")) ||
           obj.contains(QStringLiteral("minor")) ||
           obj.contains(QStringLiteral("capabilities")) ||
           obj.contains(QStringLiteral("requiredCapabilities"));
}

bool isD3SessionEnvelopeCompatible(const cohavora::wire::Json &obj) {
    if (!obj.is_object()) return false;
    if (!hasD3SessionVersionOrCapabilityKeys(obj)) {
        return true;
    }
    if (cohavora::wire::Negotiate(obj, 1, "major", false) != cohavora::wire::Compatibility::Supported) {
        return false;
    }
    if (const auto it = obj.find("minor"); it != obj.end()) {
        if (!it->is_number_unsigned() &&
            !(it->is_number_integer() && it->get<std::int64_t>() >= 0)) {
            return false;
        }
    }
    if (const auto it = obj.find("capabilities"); it != obj.end()) {
        for (const auto &cap : *it) {
            if (QString::fromStdString(cap.get_ref<const std::string &>()).trimmed().isEmpty()) {
                return false;
            }
        }
    }
    return true;
}

bool isD3SessionEnvelopeCompatibleQJson(const QJsonObject &obj) {
    if (!hasD3SessionVersionOrCapabilityKeysQJson(obj)) {
        return true;
    }
    const QJsonValue majorVal = obj.value(QStringLiteral("major"));
    if (!majorVal.isDouble()) return false;
    const double majorD = majorVal.toDouble();
    if (!std::isfinite(majorD) || std::trunc(majorD) != majorD || majorD != 1.0) {
        return false;
    }
    if (obj.contains(QStringLiteral("minor"))) {
        const QJsonValue minorVal = obj.value(QStringLiteral("minor"));
        if (!minorVal.isDouble()) return false;
        const double minorD = minorVal.toDouble();
        if (!std::isfinite(minorD) || std::trunc(minorD) != minorD ||
            minorD < 0.0 || minorD > static_cast<double>((std::numeric_limits<std::uint32_t>::max)())) {
            return false;
        }
    }
    if (obj.contains(QStringLiteral("capabilities"))) {
        const QJsonValue capsVal = obj.value(QStringLiteral("capabilities"));
        if (!capsVal.isArray()) return false;
        for (const auto &item : capsVal.toArray()) {
            if (!item.isString() || item.toString().trimmed().isEmpty()) {
                return false;
            }
        }
    }
    if (obj.contains(QStringLiteral("requiredCapabilities"))) {
        const QJsonValue reqVal = obj.value(QStringLiteral("requiredCapabilities"));
        if (!reqVal.isArray()) return false;
        if (!reqVal.toArray().isEmpty()) {
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<ParsedEventFrame> parseEventStreamFrame(const QString &jsonText) {
    const QByteArray utf8 = jsonText.toUtf8();
    const auto envelope = cohavora::wire::ParseEnvelope(
        std::string_view(utf8.constData(), static_cast<size_t>(utf8.size())));
    if (!envelope.is_object()) return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(utf8);
    if (!doc.isObject()) return std::nullopt;
    const QJsonObject root = doc.object();
    const QString type = root.value(QStringLiteral("type")).toString().trimmed();
    if (type.isEmpty()) return std::nullopt;
    ParsedEventFrame frame;
    frame.type = type;
    frame.seq = readFrameInt64(root, QStringLiteral("seq"));
    frame.timestampMs = readFrameInt64(root, QStringLiteral("timestampMs"));
    if (root.value(QStringLiteral("payload")).isObject()) {
        frame.payload = root.value(QStringLiteral("payload")).toObject();
    }
    if (isSessionContractEventType(frame.type)) {
        frame.sessionContractValid = isD3SessionEnvelopeCompatible(envelope);
    } else if (frame.type == QStringLiteral("hello_ok")) {
        const auto payloadIt = envelope.find("payload");
        if (payloadIt != envelope.end() && payloadIt->is_object()) {
            const auto missedIt = payloadIt->find("missedEvents");
            if (missedIt != payloadIt->end() && missedIt->is_array()) {
                for (const auto &item : *missedIt) {
                    if (!item.is_object()) continue;
                    bool valid = true;
                    const auto typeIt = item.find("type");
                    if (typeIt != item.end() && typeIt->is_string()) {
                        const QString subType = QString::fromStdString(
                            typeIt->get_ref<const std::string &>()).trimmed();
                        if (isSessionContractEventType(subType)) {
                            valid = isD3SessionEnvelopeCompatible(item);
                        }
                    }
                    frame.missedSessionContractValid.push_back(valid);
                }
            }
        }
    }
    return frame;
}

EventStreamHello parseEventStreamHelloPayload(const QJsonObject &payload) {
    EventStreamHello hello;
    hello.serverTimeMs = readFrameInt64(payload, QStringLiteral("serverTimeMs"));
    hello.latestSeq = readFrameInt64(payload, QStringLiteral("latestSeq"));
    hello.syncResetRequired = payload.value(QStringLiteral("syncResetRequired")).toBool(false);
    for (const auto &v : payload.value(QStringLiteral("missedEvents")).toArray()) {
        if (v.isObject()) hello.missedEvents.push_back(v.toObject());
    }
    if (payload.value(QStringLiteral("activeIncomingCall")).isObject()) {
        hello.activeIncomingCall = parseCallSession(payload.value(QStringLiteral("activeIncomingCall")).toObject());
    }
    if (payload.value(QStringLiteral("selfPresence")).isObject()) {
        hello.selfPresence = parseUserPresence(payload.value(QStringLiteral("selfPresence")).toObject());
    }
    const auto sessArr = payload.value(QStringLiteral("activeSessions")).toArray();
    hello.activeSessions.reserve(sessArr.size());
    for (const auto &item : sessArr) {
        if (item.isObject()) {
            hello.activeSessions.append(ActiveSessionInfo::fromJson(item.toObject()));
        }
    }
    return hello;
}

QString buildUserEventsWebSocketUrl(const QString &httpBaseUrl, qint64 sinceSeq) {
    return QString::fromStdString(cohavora::net_protocol::BuildUserEventsWebSocketUrl(
        httpBaseUrl.trimmed().toUtf8().toStdString(),
        sinceSeq));
}

EventStreamAuthFailureKind classifyEventStreamAuthFailure(
        unsigned int httpStatus, const std::string &handshakeDetail) {
    const auto coreKind = cohavora::net_protocol::ClassifyEventStreamAuthFailure(
        httpStatus, handshakeDetail);
    switch (coreKind) {
    case cohavora::net_protocol::EventStreamAuthFailureKind::DuplicatedLogin:
        return EventStreamAuthFailureKind::DuplicatedLogin;
    case cohavora::net_protocol::EventStreamAuthFailureKind::None:
        return EventStreamAuthFailureKind::None;
    default:
        return EventStreamAuthFailureKind::TokenInvalid;
    }
}

struct UserEventStreamClient::TransportImpl : public std::enable_shared_from_this<TransportImpl> {
    explicit TransportImpl(std::shared_ptr<QtCallbackGate<UserEventStreamClient>> gate)
        : uiGate(std::move(gate))
        , ioCtx(1)
        , sslCtx(asio::ssl::context::tls_client)
        , strand(asio::make_strand(ioCtx))
        , reconnectTimer(ioCtx)
        , heartbeatTimer(ioCtx) {
        sslCtx.set_default_verify_paths();
        sslCtx.set_verify_mode(asio::ssl::verify_peer);
    }

    ~TransportImpl() {
        shutdownThread();
    }

    void ensureThreadStarted() {
        if (threadStarted.exchange(true)) return;
        workGuard.emplace(asio::make_work_guard(ioCtx));
        worker = std::thread([this]() {
            maybeRegisterNetworkIoThreadRole();
            try {
                ioCtx.run();
            } catch (...) {
                spdlog::warn("[EventStream] io thread exited {}",
                             livekit::secure_log::ExceptionSummary("event_stream_io"));
            }
        });
    }

    void shutdownThread() {
        stopping.store(true, std::memory_order_release);
        ++connectionSerial;
        if (threadStarted.load()) {
            asio::post(strand, [this]() {
                reconnectTimer.cancel();
                heartbeatTimer.cancel();
                if (ws) {
                    ws->Abort();
                    ws.reset();
                }
                workGuard.reset();
            });
            if (worker.joinable()) worker.join();
            threadStarted.store(false);
        }
    }

    void startConnection(quint64 authGen, std::string httpBaseUrl, std::string jwtToken,
                         qint64 initialSeq, bool allowInsecure, std::string manualStatus) {
        ensureThreadStarted();
        auto self = shared_from_this();
        const uint64_t serial = ++connectionSerial;
        asio::post(strand, [self, serial, authGen, httpBaseUrl = std::move(httpBaseUrl),
                            jwtToken = std::move(jwtToken), initialSeq, allowInsecure,
                            manualStatus = std::move(manualStatus)]() mutable {
            if (self->stopping.load(std::memory_order_acquire) || serial != self->connectionSerial.load()) return;
            self->reconnectTimer.cancel();
            self->heartbeatTimer.cancel();
            if (self->ws) {
                self->ws->Abort();
                self->ws.reset();
            }
            self->activeAuthGen = authGen;
            self->baseUrl = std::move(httpBaseUrl);
            self->token = std::move(jwtToken);
            self->sinceSeq = initialSeq;
            self->allowInsecureWs = allowInsecure;
            self->manualStatusWire = std::move(manualStatus);
            self->retryAttempt = 0;
            self->spawnConnectAttempt(serial);
        });
    }

    void stopConnection() {
        const uint64_t serial = ++connectionSerial;
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        asio::post(strand, [self, serial]() {
            if (serial != self->connectionSerial.load()) return;
            self->reconnectTimer.cancel();
            self->heartbeatTimer.cancel();
            if (self->ws) {
                self->ws->Abort();
                self->ws.reset();
            }
            self->token.clear();
            self->postState(serial, EventStreamState::Disconnected);
        });
    }

    void updateSinceSeq(qint64 seq, bool forceReset = false) {
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        asio::post(strand, [self, seq, forceReset]() {
            if (forceReset || seq > self->sinceSeq) self->sinceSeq = seq;
        });
    }

    void updateManualStatus(std::string wire) {
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        asio::post(strand, [self, wire = std::move(wire)]() mutable {
            self->manualStatusWire = std::move(wire);
        });
    }

    void updateToken(std::string nextToken) {
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        asio::post(strand, [self, nextToken = std::move(nextToken)]() mutable {
            self->token = std::move(nextToken);
        });
    }

    void reconnectWithRefreshedToken(quint64 authGen, std::string nextToken) {
        ensureThreadStarted();
        auto self = shared_from_this();
        const uint64_t nextSerial = ++connectionSerial;
        asio::post(strand, [self, nextSerial, authGen, nextToken = std::move(nextToken)]() mutable {
            if (self->stopping.load(std::memory_order_acquire) ||
                nextSerial != self->connectionSerial.load() ||
                self->activeAuthGen != authGen) {
                return;
            }
            self->reconnectTimer.cancel();
            self->heartbeatTimer.cancel();
            if (self->ws) {
                self->ws->Abort();
                self->ws.reset();
            }
            self->token = std::move(nextToken);
            self->retryAttempt = 0;
            self->spawnConnectAttempt(nextSerial);
        });
    }

    void triggerReconnectFromUi(uint64_t expectedSerial) {
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        asio::post(strand, [self, expectedSerial]() {
            if (self->stopping.load(std::memory_order_acquire) ||
                expectedSerial != self->connectionSerial.load()) {
                return;
            }
            self->scheduleReconnect(expectedSerial);
        });
    }

    void sendText(std::string payload) {
        if (!threadStarted.load()) return;
        auto self = shared_from_this();
        const auto serial = connectionSerial.load();
        asio::post(strand, [self, serial, payload = std::move(payload)]() mutable {
            maybeRegisterNetworkIoThreadRole();
            if (serial != self->connectionSerial.load() || !self->ws || !self->ws->IsConnected()) return;
            auto wsRef = self->ws;
            livekit::safe_co_spawn(self->strand, [wsRef, payload = std::move(payload)]() -> asio::awaitable<void> {
                try {
                    co_await wsRef->SendText(payload);
                } catch (...) {}
            });
        });
    }

    void postState(uint64_t serial, EventStreamState state) {
        uiGate->Post([transport = weak_from_this(), serial, state](UserEventStreamClient *owner) {
            if (const auto self = transport.lock(); self && serial == self->connectionSerial.load()) {
                owner->setState(state);
            }
        });
    }

    void spawnConnectAttempt(uint64_t serial) {
        maybeRegisterNetworkIoThreadRole();
        if (stopping.load(std::memory_order_acquire) || serial != connectionSerial.load()) return;
        const QString wsUrlQ = buildUserEventsWebSocketUrl(QString::fromStdString(baseUrl), sinceSeq);
        if (wsUrlQ.isEmpty() || token.empty()) {
            postState(serial, EventStreamState::Disconnected);
            return;
        }
        const std::string wsUrl = wsUrlQ.toStdString();
        postState(serial, retryAttempt > 0 ? EventStreamState::Reconnecting : EventStreamState::Connecting);

        auto self = shared_from_this();
        livekit::safe_co_spawn(strand, [self, serial, wsUrl]() -> asio::awaitable<void> {
            if (self->stopping.load(std::memory_order_acquire) || serial != self->connectionSerial.load()) {
                co_return;
            }
            auto client = std::make_shared<livekit::WebSocketClient>(self->ioCtx, self->sslCtx);
            self->ws = client;

            std::weak_ptr<TransportImpl> weakSelf = self;
            const quint64 authGen = self->activeAuthGen;
            client->SetOnTextMessage([weakSelf, serial, authGen](const std::string &msg) {
                maybeRegisterNetworkIoThreadRole();
                auto locked = weakSelf.lock();
                if (!locked || locked->stopping.load(std::memory_order_acquire) ||
                    serial != locked->connectionSerial.load()) {
                    return;
                }
                const QString text = QString::fromUtf8(msg.data(), static_cast<int>(msg.size()));
                locked->uiGate->Post([text, authGen](UserEventStreamClient *owner) {
                    owner->dispatchFrameOnUiThread(text, authGen);
                });
            });
            client->SetOnClose([weakSelf, serial, authGen](uint16_t code, const std::string &reason) {
                auto outer = weakSelf.lock();
                if (!outer || outer->stopping.load(std::memory_order_acquire)) return;
                asio::post(outer->strand, [weakSelf, serial, authGen, code, reason]() {
                    auto locked = weakSelf.lock();
                    if (!locked || locked->stopping.load(std::memory_order_acquire) ||
                        serial != locked->connectionSerial.load()) {
                        return;
                    }
                    locked->heartbeatTimer.cancel();
                    if (code == kWsCloseCodeSessionKicked) {
                        const QString qReason = reason.empty()
                            ? QStringLiteral("duplicated_login")
                            : QString::fromUtf8(reason.data(), static_cast<int>(reason.size())).trimmed();
                        locked->uiGate->Post([authGen, qReason](UserEventStreamClient *owner) {
                            if (owner->_session.authGeneration() == authGen) {
                                emit owner->sessionKicked(qReason.isEmpty() ? QStringLiteral("duplicated_login") : qReason);
                            }
                        });
                        locked->postState(serial, EventStreamState::Disconnected);
                        return;
                    }
                    locked->scheduleReconnect(serial);
                });
            });
            client->SetOnError([weakSelf, serial](const std::error_code &ec) {
                auto outer = weakSelf.lock();
                if (!outer || outer->stopping.load(std::memory_order_acquire)) return;
                asio::post(outer->strand, [weakSelf, serial, ec]() {
                    auto locked = weakSelf.lock();
                    if (!locked || locked->stopping.load(std::memory_order_acquire) ||
                        serial != locked->connectionSerial.load()) {
                        return;
                    }
                    locked->heartbeatTimer.cancel();
                    spdlog::warn("[EventStream] ws error {}",
                                 livekit::secure_log::ErrorCodeSummary("ws_read", ec.value(), ec.category().name()));
                    locked->scheduleReconnect(serial);
                });
            });

            livekit::CredentialUrlPolicy policy;
            policy.allow_insecure = self->allowInsecureWs;
            const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            livekit::WebSocketClient::HeaderList headers;
            headers.emplace_back("token", self->token);
            headers.emplace_back("operationID", "ws-" + std::to_string(nowMs) + "-" + std::to_string(serial));

            // Pass empty LiveKit access_token so token travels ONLY via Header (never URL query).
            const auto ec = co_await client->Connect(wsUrl, std::string(), kWsConnectTimeout, policy, std::move(headers));
            if (self->stopping.load(std::memory_order_acquire) || serial != self->connectionSerial.load()) {
                client->Abort();
                co_return;
            }
            if (ec) {
                const auto httpStatus = livekit::WebSocketHttpStatus(ec);
                spdlog::warn("[EventStream] connect failed {}",
                             livekit::secure_log::ErrorCodeSummary("ws_connect", httpStatus.value_or(ec.value()), "ws"));
                if (httpStatus && (*httpStatus == 401 || *httpStatus == 403 ||
                                   *httpStatus == 502 || *httpStatus == 503 || *httpStatus == 504)) {
                    const auto rejection = cohavora::auth::ClassifyCredentialRejectionV2(
                        static_cast<int>(*httpStatus), 0, client->LastHandshakeErrorDetail());
                    if (rejection == cohavora::auth::CredentialRejectionV2::TransientBackendUnavailable ||
                        rejection == cohavora::auth::CredentialRejectionV2::None) {
                        self->scheduleReconnect(serial);
                        co_return;
                    }
                    if (rejection == cohavora::auth::CredentialRejectionV2::RecoverableAccessExpired) {
                        std::weak_ptr<TransportImpl> weakTransport = self;
                        const std::string usedToken = self->token;
                        self->uiGate->Post([authGen, serial, weakTransport, usedToken](UserEventStreamClient *owner) {
                            owner->handleRecoverableWsAuthExpired(
                                authGen, serial, weakTransport, QString::fromStdString(usedToken));
                        });
                        co_return;
                    }
                    QString kickReason = QStringLiteral("token_revoked");
                    if (rejection == cohavora::auth::CredentialRejectionV2::TerminalDuplicatedLogin) {
                        kickReason = QStringLiteral("duplicated_login");
                    } else if (rejection == cohavora::auth::CredentialRejectionV2::TerminalPasswordChanged) {
                        kickReason = QStringLiteral("password_changed");
                    } else if (rejection == cohavora::auth::CredentialRejectionV2::TerminalAccountDisabled) {
                        kickReason = QStringLiteral("account_disabled");
                    } else if (rejection == cohavora::auth::CredentialRejectionV2::TerminalRefreshExpired) {
                        kickReason = QStringLiteral("refresh_expired");
                    }
                    self->uiGate->Post([authGen, kickReason](UserEventStreamClient *owner) {
                        if (owner->_session.authGeneration() == authGen) {
                            emit owner->sessionKicked(kickReason);
                        }
                    });
                    self->postState(serial, EventStreamState::Disconnected);
                    co_return;
                }
                self->scheduleReconnect(serial);
                co_return;
            }

            self->retryAttempt = 0;
            self->postState(serial, EventStreamState::Connected);
            client->StartRead();
            self->startHeartbeat(serial);
        });
    }

    void startHeartbeat(uint64_t serial) {
        if (stopping.load(std::memory_order_acquire) || serial != connectionSerial.load()) return;
        heartbeatTimer.expires_after(kHeartbeatInterval);
        auto self = shared_from_this();
        heartbeatTimer.async_wait(asio::bind_executor(strand, [self, serial](const std::error_code &ec) {
            maybeRegisterNetworkIoThreadRole();
            if (ec || self->stopping.load(std::memory_order_acquire) || serial != self->connectionSerial.load()) return;
            if (!self->ws || !self->ws->IsConnected()) return;
            const std::string pingJson = "{\"type\":\"ping\",\"manualStatus\":\"" + self->manualStatusWire + "\"}";
            auto wsRef = self->ws;
            livekit::safe_co_spawn(self->strand, [wsRef, pingJson]() -> asio::awaitable<void> {
                try {
                    co_await wsRef->SendText(pingJson);
                } catch (...) {}
            });
            self->startHeartbeat(serial);
        }));
    }

    void scheduleReconnect(uint64_t serial) {
        if (stopping.load(std::memory_order_acquire) || serial != connectionSerial.load()) return;
        if (ws) {
            ws->Abort();
            ws.reset();
        }
        postState(serial, EventStreamState::Reconnecting);
        static thread_local std::mt19937 rng{std::random_device{}()};
        const auto delayMs = cohavora::events::RetryDelayMs(
            cohavora::events::kInitialRetryMs, cohavora::events::kMaximumRetryMs,
            retryAttempt, std::uniform_int_distribution<int>(0, 999)(rng));
        if (retryAttempt < 63) ++retryAttempt;

        reconnectTimer.expires_after(std::chrono::milliseconds(delayMs));
        auto self = shared_from_this();
        reconnectTimer.async_wait(asio::bind_executor(strand, [self, serial](const std::error_code &ec) {
            if (ec || self->stopping.load(std::memory_order_acquire) || serial != self->connectionSerial.load()) return;
            self->spawnConnectAttempt(serial);
        }));
    }

    std::shared_ptr<QtCallbackGate<UserEventStreamClient>> uiGate;
    asio::io_context ioCtx;
    asio::ssl::context sslCtx;
    asio::strand<asio::io_context::executor_type> strand;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> workGuard;
    std::thread worker;
    std::atomic<bool> threadStarted{false};
    std::atomic<bool> stopping{false};
    std::atomic<uint64_t> connectionSerial{0};

    asio::steady_timer reconnectTimer;
    asio::steady_timer heartbeatTimer;
    std::shared_ptr<livekit::WebSocketClient> ws;

    quint64 activeAuthGen = 0;
    std::string baseUrl;
    std::string token;
    qint64 sinceSeq = 0;
    bool allowInsecureWs = false;
    std::string manualStatusWire = "online";
    int retryAttempt = 0;
};

UserEventStreamClient::UserEventStreamClient(SessionManager &session, QObject *parent)
    : QObject(parent)
    , _session(session)
    , _transport(std::make_shared<TransportImpl>(QtCallbackGate<UserEventStreamClient>::Create(this))) {
    qRegisterMetaType<EventStreamState>();
    qRegisterMetaType<EventStreamHello>();
    qRegisterMetaType<std::vector<UserPresence>>();

    connect(&_session, &SessionManager::authenticationReset, this, [this](quint64) {
        handleSessionReset();
    });
    connect(&_session, &SessionManager::loggedOut, this, [this]() {
        handleSessionReset();
    });
    connect(&_session, &SessionManager::sessionInvalidated, this, [this](SessionInvalidationReason) {
        handleSessionReset();
    });
    connect(&_session, &SessionManager::loggedIn, this, [this](const UserInfo &) {
        handleSessionLoggedIn();
    });
    connect(&_session, &SessionManager::accessTokenRefreshed, this, [this](const QString &newToken) {
        _transport->updateToken(newToken.toStdString());
    });
}

UserEventStreamClient::~UserEventStreamClient() {
    _transport->uiGate->Revoke();
    _transport->shutdownThread();
}

void UserEventStreamClient::setInitialSinceSeq(qint64 seq, bool forceReset) {
    if (seq >= 0) {
        _lastSeq = seq;
        _transport->updateSinceSeq(seq, forceReset);
    }
}

void UserEventStreamClient::setManualPresenceStatus(PresenceStatus status) {
    _manualStatus = (status == PresenceStatus::Away) ? PresenceStatus::Away : PresenceStatus::Online;
    _transport->updateManualStatus(presenceStatusToWire(_manualStatus).toStdString());
    if (_state == EventStreamState::Connected) {
        QJsonObject ping;
        ping.insert(QStringLiteral("type"), QStringLiteral("ping"));
        ping.insert(QStringLiteral("manualStatus"), presenceStatusToWire(_manualStatus));
        sendJsonFrame(ping);
    }
}

void UserEventStreamClient::start() {
    _started = true;
    if (!_session.isLoggedIn() || _session.isGuestSession() ||
        _session.token().isEmpty() || _session.serverBaseUrl().isEmpty()) {
        return;
    }
    const auto authGen = _session.authGeneration();
    if (_startedAuthGen == authGen && _state != EventStreamState::Disconnected) {
        return;
    }
    _startedAuthGen = authGen;
    _transport->startConnection(
        authGen,
        _session.serverBaseUrl().toStdString(),
        _session.token().toStdString(),
        _lastSeq,
        _session.isDebugHttp(),
        presenceStatusToWire(_manualStatus).toStdString());
}

void UserEventStreamClient::stop() {
    _started = false;
    _startedAuthGen = 0;
    _transport->stopConnection();
    setState(EventStreamState::Disconnected);
}

void UserEventStreamClient::sendPresenceWatch(
        const std::optional<QStringList> &fixedUserIds,
        const std::optional<QStringList> &viewportUserIds) {
    if (fixedUserIds) {
        _cachedFixedWatch = *fixedUserIds;
        _hasFixedWatch = true;
    }
    if (viewportUserIds) {
        _cachedViewportWatch = *viewportUserIds;
        _hasViewportWatch = true;
    }
    if (_state != EventStreamState::Connected) return;

    QJsonObject frame;
    frame.insert(QStringLiteral("type"), QStringLiteral("presence.watch"));
    if (fixedUserIds) {
        QJsonArray arr;
        for (const auto &id : *fixedUserIds) arr.append(id);
        frame.insert(QStringLiteral("fixedUserIDs"), arr);
    }
    if (viewportUserIds) {
        QJsonArray arr;
        for (const auto &id : *viewportUserIds) arr.append(id);
        frame.insert(QStringLiteral("userIDs"), arr);
    }
    sendJsonFrame(frame);
}

void UserEventStreamClient::sendGuildWatch(const QStringList &guildIds) {
    QStringList deduped;
    deduped.reserve(std::min<int>(guildIds.size(), static_cast<int>(cohavora::net_protocol::kMaxGuildWatchIds)));
    for (const auto &raw : guildIds) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty() || deduped.contains(trimmed)) continue;
        deduped.push_back(trimmed);
        if (static_cast<size_t>(deduped.size()) >= cohavora::net_protocol::kMaxGuildWatchIds) {
            break;
        }
    }
    _cachedGuildWatch = std::move(deduped);
    _hasGuildWatch = true;
    sendCachedGuildWatchIfConnected();
}

void UserEventStreamClient::sendCachedGuildWatchIfConnected() {
    if (!_hasGuildWatch || _state != EventStreamState::Connected) {
        return;
    }
    std::vector<std::string> stdIds;
    stdIds.reserve(static_cast<size_t>(_cachedGuildWatch.size()));
    for (const auto &id : _cachedGuildWatch) {
        stdIds.push_back(id.toUtf8().toStdString());
    }
    const std::string payload = cohavora::net_protocol::BuildGuildWatchFrameJson(stdIds);
    if (!payload.empty()) {
        _transport->sendText(payload);
    }
}

void UserEventStreamClient::ingestRawTextFrameForTesting(const QString &text, quint64 expectedAuthGeneration) {
    dispatchFrameOnUiThread(text, expectedAuthGeneration);
}

void UserEventStreamClient::handleSessionReset() {
    _lastSeq = 0;
    _startedAuthGen = 0;
    _hasFixedWatch = false;
    _hasViewportWatch = false;
    _hasGuildWatch = false;
    _cachedFixedWatch.clear();
    _cachedViewportWatch.clear();
    _cachedGuildWatch.clear();
    _transport->updateSinceSeq(0, /*forceReset=*/true);
    _transport->stopConnection();
    setState(EventStreamState::Disconnected);
}

void UserEventStreamClient::handleSessionLoggedIn() {
    if (_started) {
        start();
    }
}

void UserEventStreamClient::handleRecoverableWsAuthExpired(
    quint64 authGen,
    uint64_t serial,
    std::weak_ptr<TransportImpl> transport,
    const QString &usedToken) {
    if (!_session.isLoggedIn() || _session.authGeneration() != authGen || !_started) {
        return;
    }
    const auto initialLocked = transport.lock();
    if (!initialLocked || serial != initialLocked->connectionSerial.load()) {
        return;
    }
    const QPointer<UserEventStreamClient> self(this);
    _session.requestAccessTokenRefresh(
        usedToken,
        [self, authGen, serial, transport](OpenMeetingHttpClient::TokenRefreshStatus status, const QString &newToken) {
            if (!self || self->_session.authGeneration() != authGen || !self->_started) {
                return;
            }
            const auto locked = transport.lock();
            if (!locked || serial != locked->connectionSerial.load()) {
                return;
            }
            if (status == OpenMeetingHttpClient::TokenRefreshStatus::Refreshed && !newToken.isEmpty()) {
                self->_startedAuthGen = authGen;
                locked->reconnectWithRefreshedToken(authGen, newToken.toStdString());
            } else if (status == OpenMeetingHttpClient::TokenRefreshStatus::TransientFailure) {
                locked->triggerReconnectFromUi(serial);
            } else {
                self->setState(EventStreamState::Disconnected);
            }
        });
}

void UserEventStreamClient::setState(EventStreamState next) {
    if (_state == next) return;
    _state = next;
    const QPointer<UserEventStreamClient> self(this);
    const auto serial = _transport->connectionSerial.load();
    emit stateChanged(_state);
    if (!self || serial != _transport->connectionSerial.load()) return;
    if (_state == EventStreamState::Connected && (_hasFixedWatch || _hasViewportWatch)) {
        sendPresenceWatch(
            _hasFixedWatch ? std::optional<QStringList>(_cachedFixedWatch) : std::nullopt,
            _hasViewportWatch ? std::optional<QStringList>(_cachedViewportWatch) : std::nullopt);
    }
}

void UserEventStreamClient::sendJsonFrame(const QJsonObject &frame) {
    const QByteArray bytes = QJsonDocument(frame).toJson(QJsonDocument::Compact);
    _transport->sendText(std::string(bytes.constData(), static_cast<size_t>(bytes.size())));
}

void UserEventStreamClient::dispatchFrameOnUiThread(const QString &text, quint64 authGen) {
    if (!_session.isLoggedIn() || _session.authGeneration() != authGen) {
        return;
    }
    const auto parsed = parseEventStreamFrame(text);
    if (!parsed) return;
    dispatchSingleEvent(*parsed, authGen);
}

void UserEventStreamClient::dispatchSingleEvent(const ParsedEventFrame &frame, quint64 authGen) {
    const QPointer<UserEventStreamClient> self(this);
    const auto current = [&] { return self && _session.isLoggedIn() && _session.authGeneration() == authGen; };
    const auto confirm = [&](qint64 seq) {
        if (current() && seq > _lastSeq) {
            setInitialSinceSeq(seq);
            emit syncSeqAdvanced(seq);
        }
    };
    if (frame.type == QStringLiteral("hello_ok")) {
        const auto hello = parseEventStreamHelloPayload(frame.payload);
        if (frame.payload.contains(QStringLiteral("activeSessions"))) {
            _session.setActiveSessions(hello.activeSessions);
        }
        if (hello.syncResetRequired) {
            setInitialSinceSeq(0, /*forceReset=*/true);
            emit syncResetRequired();
            if (!current()) return;
        }
        emit helloReceived(hello);
        if (!current()) return;
        sendCachedGuildWatchIfConnected();
        if (!hello.syncResetRequired) {
            for (size_t i = 0; i < hello.missedEvents.size(); ++i) {
                const auto &missedObj = hello.missedEvents[i];
                ParsedEventFrame sub;
                sub.type = missedObj.value(QStringLiteral("type")).toString().trimmed();
                sub.seq = readFrameInt64(missedObj, QStringLiteral("seq"));
                sub.timestampMs = readFrameInt64(missedObj, QStringLiteral("timestampMs"));
                sub.payload = missedObj.value(QStringLiteral("payload")).toObject();
                if (isSessionContractEventType(sub.type)) {
                    sub.sessionContractValid =
                        (i >= frame.missedSessionContractValid.size() ||
                         frame.missedSessionContractValid[i]) &&
                        isD3SessionEnvelopeCompatibleQJson(missedObj);
                }
                if (!sub.type.isEmpty() && sub.type != QStringLiteral("hello_ok")) {
                    dispatchSingleEvent(sub, authGen);
                    if (!current()) return;
                }
            }
        }
        if (hello.selfPresence) {
            emit presenceBatchReceived({*hello.selfPresence});
            if (!current()) return;
        }
        if (hello.activeIncomingCall) {
            emit callIncoming(*hello.activeIncomingCall);
        }
        confirm(hello.syncResetRequired ? hello.latestSeq : std::max(frame.seq, hello.latestSeq));
        return;
    }
    if (isSessionContractEventType(frame.type) && !frame.sessionContractValid) {
        return;
    }
    if (frame.seq > 0 && frame.seq <= _lastSeq) return;
    deliverEvent(frame);
    confirm(frame.seq);
}

void UserEventStreamClient::deliverEvent(const ParsedEventFrame &frame) {
    const QString &t = frame.type;
    if (isSessionContractEventType(t) && !frame.sessionContractValid) {
        return;
    }
    if (t == QStringLiteral("pong")) {
        if (frame.payload.value(QStringLiteral("selfPresence")).isObject()) {
            emit presenceBatchReceived({parseUserPresence(frame.payload.value(QStringLiteral("selfPresence")).toObject())});
        }
        return;
    }
    if (t == QStringLiteral("session.kicked")) {
        const QString reason = frame.payload.value(QStringLiteral("reason")).toString(QStringLiteral("duplicated_login"));
        emit sessionKicked(reason);
        return;
    }
    if (t == QStringLiteral("session.devices_changed")) {
        const auto arrVal = frame.payload.value(QStringLiteral("activeSessions"));
        if (!arrVal.isArray()) {
            return;
        }
        QList<ActiveSessionInfo> list;
        const auto arr = arrVal.toArray();
        list.reserve(arr.size());
        const QString currentSid = _session.currentSessionId();
        for (const auto &v : arr) {
            if (!v.isObject()) {
                return;
            }
            auto info = ActiveSessionInfo::fromJson(v.toObject());
            if (!currentSid.isEmpty() && !info.sessionId.isEmpty()) {
                info.isCurrent = (info.sessionId == currentSid);
            }
            list.append(std::move(info));
        }
        _session.setActiveSessions(list);
        emit sessionDevicesChanged(list);
        return;
    }
    if (t == QStringLiteral("call.handled_elsewhere")) {
        const QString callId = frame.payload.value(QStringLiteral("callID")).toString();
        const QString action = frame.payload.value(QStringLiteral("action")).toString();
        const QString handledSessionId = frame.payload.value(QStringLiteral("handledSessionID")).toString();
        emit callHandledElsewhere(callId, action, handledSessionId);
        return;
    }
    if (t == QStringLiteral("contact.relation_updated")) {
        emit contactRelationUpdated(frame.payload);
        return;
    }
    if (t == QStringLiteral("contact.request_received")) {
        emit contactRequestReceived(frame.payload);
        return;
    }
    if (t == QStringLiteral("contact.request_handled")) {
        emit contactRequestHandled(frame.payload);
        return;
    }
    if (t == QStringLiteral("org.tree_updated")) {
        emit orgTreeUpdated(readFrameInt64(frame.payload, QStringLiteral("treeVersion")));
        return;
    }
    if (t == QStringLiteral("meeting.invited")) {
        emit meetingInvited(frame.payload);
        return;
    }
    if (t == QStringLiteral("presence.changed_batch")) {
        std::vector<UserPresence> items;
        for (const auto &v : frame.payload.value(QStringLiteral("items")).toArray()) {
            if (v.isObject()) items.push_back(parseUserPresence(v.toObject()));
        }
        if (!items.empty()) emit presenceBatchReceived(items);
        return;
    }
    if (t == QStringLiteral("call.incoming")) {
        emit callIncoming(parseCallSession(frame.payload));
        return;
    }
    if (t == QStringLiteral("call.accepted")) {
        const auto evt = parseCallAcceptedEvent(frame.payload);
        QString callId = evt.session.callId.trimmed();
        if (callId.isEmpty()) {
            callId = frame.payload.value(QStringLiteral("callID")).toString().trimmed();
        }
        if (!callId.isEmpty() && _state == EventStreamState::Connected) {
            const std::string ackJson = cohavora::net_protocol::BuildCallAcceptedAckFrameJson(
                callId.toUtf8().toStdString());
            if (!ackJson.empty()) {
                _transport->sendText(ackJson);
            }
        }
        emit callAccepted(evt);
        return;
    }
    if (t == QStringLiteral("call.rejected")) {
        emit callRejected(parseCallSession(frame.payload));
        return;
    }
    if (t == QStringLiteral("call.cancelled")) {
        emit callCancelled(parseCallSession(frame.payload));
        return;
    }
    if (t == QStringLiteral("call.timeout")) {
        emit callTimeout(parseCallSession(frame.payload));
        return;
    }
    if (t == QStringLiteral("guild.joined")) {
        emit guildJoined(frame.payload);
        return;
    }
    if (t == QStringLiteral("guild.left")) {
        emit guildLeft(frame.payload);
        return;
    }
    if (t == QStringLiteral("guild.structure_updated")) {
        emit guildStructureUpdated(frame.payload);
        return;
    }
    if (t == QStringLiteral("guild.member_role_updated")) {
        emit guildMemberRoleUpdated(frame.payload);
        return;
    }
    if (t == QStringLiteral("guild.voice_state_updated")) {
        emit guildVoiceStateUpdated(frame.payload);
        return;
    }
    if (t == QStringLiteral("channel.message_created")) {
        emit channelMessageCreated(frame.payload);
        return;
    }
    if (t == QStringLiteral("channel.message_updated")) {
        emit channelMessageUpdated(frame.payload);
        return;
    }
    if (t == QStringLiteral("channel.message_deleted")) {
        emit channelMessageDeleted(frame.payload);
        return;
    }
    if (t == QStringLiteral("dm.message_created")) {
        emit dmMessageCreated(frame.payload);
        return;
    }
}

} // namespace OpenMeeting
