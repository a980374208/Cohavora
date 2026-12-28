// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "openmeeting_http_client.h"
#include "src/net/account_credentials_policy.h"
#include "src/net/service_endpoint_policy.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include <QtCore/QUrl>
#include <QtCore/QDebug>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtCore/qscopeguard.h>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QSslConfiguration>
#include <QtNetwork/QSslSocket>
#include <openssl/crypto.h>

namespace OpenMeeting {
namespace {

bool rejectInvalidCredentials(QObject *context, const QString &account,
                              const QString &password, ResultCallback<UserInfo> &callback) {
    const auto validation = validateAccountCredentials(account, password);
    if (validation == CredentialValidationError::None) return false;

    HttpError error;
    error.code = static_cast<int>(ErrorCode::InvalidCredentials);
    error.message = credentialValidationMessage(validation);
    error.failureLayer = HttpFailureLayer::Policy;
    QTimer::singleShot(0, context, [callback = std::move(callback), error]() {
        if (callback) callback(false, UserInfo{}, error);
    });
    return true;
}

HttpError parseError(const HttpError &source, const QString &message) {
    auto error = source;
    error.code = static_cast<int>(ErrorCode::ParseError);
    error.message = message;
    error.failureLayer = HttpFailureLayer::Parse;
    if (!source.requestId.isEmpty()) {
        livekit::diagnostic::Event event;
        event.kind = livekit::diagnostic::EventKind::HttpResponseDecodeFailed;
        event.thread_role = livekit::diagnostic::ThreadRole::Ui;
        event.error_layer = livekit::diagnostic::ErrorLayer::Parse;
        event.outcome = livekit::diagnostic::Outcome::Failure;
        event.http_status = source.httpStatus;
        event.context.request_id.Assign(source.requestId.toStdString());
        event.context.legacy_operation_id.Assign(source.operationId.toStdString());
        event.context.parent_operation_id.Assign(source.parentOperationId.toStdString());
        event.context.anonymous_session_id.Assign(source.anonymousSessionId.toStdString());
        livekit::diagnostic::EmitBusinessEvent(event);
    }
    return error;
}

livekit::diagnostic::Route DiagnosticRoute(const QString &path) noexcept {
    using Route = livekit::diagnostic::Route;
    if (path == QStringLiteral("/user/login")) return Route::Login;
    if (path == QStringLiteral("/user/logout")) return Route::Logout;
    if (path == QStringLiteral("/admin/user/register")) return Route::Register;
    if (path == QStringLiteral("/meeting/create_immediate_meeting")) return Route::CreateMeeting;
    if (path == QStringLiteral("/meeting/join_meeting")) return Route::JoinMeeting;
    if (path == QStringLiteral("/meeting/get_meeting_token")) return Route::GetMeetingToken;
    if (path == QStringLiteral("/meeting/get_meetings")) return Route::GetMeetings;
    if (path == QStringLiteral("/meeting/get_meeting")) return Route::GetMeeting;
    if (path == QStringLiteral("/meeting/book_meeting")) return Route::BookMeeting;
    if (path == QStringLiteral("/meeting/update_meeting")) return Route::UpdateMeeting;
    if (path == QStringLiteral("/meeting/end_meeting")) return Route::EndMeeting;
    if (path == QStringLiteral("/meeting/leave_meeting")) return Route::LeaveMeeting;
    return Route::Unknown;
}

livekit::diagnostic::ErrorLayer DiagnosticLayer(HttpFailureLayer layer) noexcept {
    using Layer = livekit::diagnostic::ErrorLayer;
    switch (layer) {
    case HttpFailureLayer::Policy: return Layer::Policy;
    case HttpFailureLayer::Http: return Layer::Http;
    case HttpFailureLayer::Network: return Layer::Network;
    case HttpFailureLayer::Business: return Layer::Business;
    case HttpFailureLayer::Parse: return Layer::Parse;
    default: return Layer::None;
    }
}

HttpError supersededRequest() {
    HttpError error;
    error.code = static_cast<int>(ErrorCode::RequestSuperseded);
    error.failureLayer = HttpFailureLayer::Policy;
    error.message = QCoreApplication::translate("MeetingUI", "The request was superseded by a session change.");
    return error;
}

bool isTransientTransportError(QNetworkReply::NetworkError error) noexcept {
    switch (error) {
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
        return true;
    default:
        return false;
    }
}

} // namespace

struct OpenMeetingHttpClient::PostAttemptContext {
    QUrl targetUrl;
    QString path;
    QString opId;
    QByteArray postData;
    QByteArray authToken;
    std::optional<bool> creationEncryption;
    bool authenticated = true;
    bool retryable = false;
    bool allowStaleResponse = false;
    bool hasReplayedAfterRefresh = false;
    quint64 revision = 0;
    quint64 stateRevision = 0;
    QString service;
    std::function<void(bool ok, const QJsonValue &data, HttpError error)> finish;

    ~PostAttemptContext() {
        if (!postData.isEmpty() &&
            (path == QStringLiteral("/user/update_user_password") ||
             path == QStringLiteral("/user/login") ||
             path == QStringLiteral("/user/refresh_token") ||
             path == QStringLiteral("/admin/user/register") ||
             path == QStringLiteral("/meeting/join_meeting"))) {
            OPENSSL_cleanse(postData.data(), static_cast<size_t>(postData.size()));
            postData.clear();
        }
        if (!authToken.isEmpty()) {
            OPENSSL_cleanse(authToken.data(), static_cast<size_t>(authToken.size()));
            authToken.clear();
        }
    }
};

OpenMeetingHttpClient::OpenMeetingHttpClient(QObject *parent)
    : OpenMeetingHttpClient(std::make_unique<QNetworkAccessManager>(), parent) {
}

OpenMeetingHttpClient::OpenMeetingHttpClient(
        std::unique_ptr<QNetworkAccessManager> networkManager, QObject *parent)
    : QObject(parent)
    , _nam(std::move(networkManager)) {
    Q_ASSERT(_nam);
    _nam->setParent(this);
    // Connect directly to audio/video meeting services to avoid 502 errors caused by local HTTP proxy tools (e.g., Clash 127.0.0.1:7890) intercepting non-standard ports
    _nam->setProxy(QNetworkProxy::NoProxy);
}

OpenMeetingHttpClient &OpenMeetingHttpClient::instance() {
    static OpenMeetingHttpClient s_instance;
    return s_instance;
}

void OpenMeetingHttpClient::setBaseUrl(const QString &url) {
    const auto policy = evaluateServiceEndpoint(url);
    const auto effectiveUrl = policy.status == ServiceEndpointStatus::InvalidUrl ||
            policy.status == ServiceEndpointStatus::Unconfigured
        ? QString() : policy.canonicalUrl;
    if (_baseUrl == effectiveUrl) return;
    _baseUrl = effectiveUrl;
    _lastRejectedStateRevision.reset();
    _lastRejectedService.clear();
    setCurrentUser(UserInfo{});
}

void OpenMeetingHttpClient::setToken(const QString &token) {
    ++_authRevision;
    ++_authStateRevision;
    if (!token.isEmpty()) {
        _lastRejectedStateRevision.reset();
        _lastRejectedService.clear();
    }
    _token = token;
    _currentUser.token = token;
}

void OpenMeetingHttpClient::setTokenRefreshHandler(TokenRefreshHandler handler) {
    _tokenRefreshHandler = std::move(handler);
}

void OpenMeetingHttpClient::setCurrentUser(const UserInfo &user) {
    ++_authRevision;
    commitCurrentUser(user);
}

void OpenMeetingHttpClient::commitCurrentUser(const UserInfo &user) {
    ++_authStateRevision;
    if (!user.token.isEmpty()) {
        _lastRejectedStateRevision.reset();
        _lastRejectedService.clear();
    }
    _currentUser = user;
    _token = user.token;
}

void OpenMeetingHttpClient::updateRefreshedToken(const QString &newToken) {
    if (!newToken.isEmpty()) {
        _lastRejectedStateRevision.reset();
        _lastRejectedService.clear();
    }
    _token = newToken;
    _currentUser.token = newToken;
}

bool OpenMeetingHttpClient::tryHandleRecoverableTokenExpiry(
    const std::shared_ptr<PostAttemptContext> &attemptContext,
    const HttpError &err,
    const QJsonValue &dataVal,
    const std::function<bool()> &isCurrent) {
    if (!attemptContext || !attemptContext->authenticated || !isCurrent() ||
        attemptContext->hasReplayedAfterRefresh || !_tokenRefreshHandler ||
        _currentUser.refreshToken.isEmpty() ||
        !cohavora::auth::CanReplayAfterTokenRefresh(attemptContext->path.toStdString())) {
        return false;
    }
    const auto rejection = cohavora::auth::ClassifyCredentialRejectionV2(
        err.httpStatus, err.businessCode != 0 ? err.businessCode : err.code, {});
    if (rejection != cohavora::auth::CredentialRejectionV2::RecoverableAccessExpired) {
        return false;
    }

    const QPointer<OpenMeetingHttpClient> self(this);
    const QString failedToken = QString::fromUtf8(attemptContext->authToken);
    _tokenRefreshHandler(failedToken, [self, attemptContext, err, dataVal, isCurrent](
            TokenRefreshStatus status, const QString &newToken) {
        if (status == TokenRefreshStatus::Refreshed && !newToken.isEmpty()) {
            if (!self || !isCurrent()) {
                attemptContext->finish(false, QJsonValue(), supersededRequest());
                return;
            }
            attemptContext->hasReplayedAfterRefresh = true;
            attemptContext->authToken = newToken.toUtf8();
            attemptContext->opId = QString::number(QDateTime::currentMSecsSinceEpoch());
            self->sendPostAttempt(attemptContext, 1);
            return;
        }
        if (status == TokenRefreshStatus::TerminalFailure && self && self->_token.isEmpty()) {
            self->_lastRejectedStateRevision = attemptContext->stateRevision;
            self->_lastRejectedService = attemptContext->service;
        }
        attemptContext->finish(false, dataVal, err);
    });
    return true;
}

void OpenMeetingHttpClient::sendPost(
    const QString &path,
    const QJsonObject &body,
    std::function<void(bool ok, const QJsonValue &data, const HttpError &err)> cb,
    bool authenticated, HttpRequestContext context) {
    sendPostToEndpoint(_baseUrl, path, body, std::move(cb), authenticated,
                       std::move(context));
}

void OpenMeetingHttpClient::sendPostToEndpoint(
    const QString &endpointBaseUrl,
    const QString &path,
    const QJsonObject &body,
    std::function<void(bool ok, const QJsonValue &data, const HttpError &err)> cb,
    bool authenticated, HttpRequestContext context) {

    const auto opId = QString::number(QDateTime::currentMSecsSinceEpoch());
    const auto requestId = QUuid::createUuid().toString(QUuid::Id128);
    const auto startedAt = std::chrono::steady_clock::now();
    const auto route = DiagnosticRoute(path);
    livekit::diagnostic::Context diagnosticContext;
    diagnosticContext.request_id.Assign(requestId.toStdString());
    diagnosticContext.legacy_operation_id.Assign(opId.toStdString());
    diagnosticContext.parent_operation_id.Assign(context.parentOperationId.toStdString());
    diagnosticContext.anonymous_session_id.Assign(context.anonymousSessionId.toStdString());
    auto started = livekit::diagnostic::Event{};
    started.kind = livekit::diagnostic::EventKind::HttpRequestStarted;
    started.thread_role = livekit::diagnostic::ThreadRole::Ui;
    started.context = diagnosticContext;
    started.route = route;
    livekit::diagnostic::EmitBusinessEvent(started);
    auto finish = [cb = std::move(cb), requestId, opId,
                   context = std::move(context), diagnosticContext,
                   startedAt, route](bool ok, const QJsonValue &data,
                                     HttpError error) {
        error.operationId = opId;
        error.requestId = requestId;
        error.parentOperationId = context.parentOperationId;
        error.anonymousSessionId = context.anonymousSessionId;
        auto completed = livekit::diagnostic::Event{};
        completed.kind = livekit::diagnostic::EventKind::HttpRequestCompleted;
        completed.thread_role = livekit::diagnostic::ThreadRole::Ui;
        completed.context = diagnosticContext;
        completed.route = route;
        completed.outcome = ok ? livekit::diagnostic::Outcome::Success
                               : livekit::diagnostic::Outcome::Failure;
        completed.error_layer = DiagnosticLayer(error.failureLayer);
        completed.http_status = error.httpStatus;
        completed.network_error = error.networkError;
        completed.business_code = error.businessCode;
        completed.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt).count();
        livekit::diagnostic::EmitBusinessEvent(completed);
        if (cb) cb(ok, data, error);
    };
    const auto basePolicy = evaluateServiceEndpoint(endpointBaseUrl);
    const bool internalPath = path.startsWith('/') && !path.startsWith("//") &&
        !path.contains('?') && !path.contains('#');
    const QString fullUrl = internalPath ? basePolicy.canonicalUrl + path : QString();
    const auto requestPolicy = evaluateServiceEndpoint(fullUrl);
    const QUrl baseUrl(basePolicy.canonicalUrl, QUrl::StrictMode);
    const QUrl targetUrl(requestPolicy.canonicalUrl, QUrl::StrictMode);
    const bool tlsAvailable = targetUrl.scheme() != QStringLiteral("https") ||
        QSslSocket::supportsSsl();
    const bool sameOrigin = internalPath && basePolicy.requestAllowed() &&
        requestPolicy.requestAllowed() && baseUrl.scheme() == targetUrl.scheme() &&
        baseUrl.host() == targetUrl.host() && baseUrl.port(-1) == targetUrl.port(-1);
    if (!sameOrigin || !tlsAvailable) {
        HttpError error;
        const auto status = !basePolicy.requestAllowed() ? basePolicy.status : requestPolicy.status;
        error.code = static_cast<int>(!tlsAvailable ? ErrorCode::NetworkError
            : status == ServiceEndpointStatus::InsecureTransportBlocked
                ? ErrorCode::InsecureTransport : ErrorCode::InvalidServiceUrl);
        error.message = !tlsAvailable
            ? QCoreApplication::translate("MeetingUI", "HTTPS is not supported in this environment. The request was canceled.")
            : serviceEndpointErrorMessage(status);
        if (error.message.isEmpty()) {
            error.message = QCoreApplication::translate("MeetingUI", "The request URL does not belong to the configured server.");
        }
        error.operationId = opId;
        error.failureLayer = HttpFailureLayer::Policy;
        QTimer::singleShot(0, this, [finish = std::move(finish), error]() {
            finish(false, QJsonValue(), error);
        });
        return;
    }

    auto attemptContext = std::make_shared<PostAttemptContext>();
    attemptContext->targetUrl = targetUrl;
    attemptContext->path = path;
    if (path == QStringLiteral("/meeting/create_immediate_meeting")
            || path == QStringLiteral("/meeting/book_meeting"))
        attemptContext->creationEncryption = context.creationEncryption;
    attemptContext->opId = opId;
    attemptContext->postData = QJsonDocument(body).toJson(QJsonDocument::Compact);
    if (authenticated && !_token.isEmpty()) {
        attemptContext->authToken = _token.toUtf8();
    }
    attemptContext->authenticated = authenticated;
    attemptContext->retryable = cohavora::auth::CanRetryWithoutResponse(path.toStdString());
    attemptContext->allowStaleResponse = (path == QStringLiteral("/user/logout"));
    attemptContext->revision = _authRevision;
    attemptContext->stateRevision = _authStateRevision;
    attemptContext->service = _baseUrl;
    attemptContext->finish = std::move(finish);
    sendPostAttempt(attemptContext, 1);
}

void OpenMeetingHttpClient::sendPostAttempt(
    const std::shared_ptr<PostAttemptContext> &attemptContext, int attempt) {
    const auto now = std::chrono::steady_clock::now();
    if (_inFlightRequests == 0 && _hasNetworkActivity && _idleConnectionCacheMaxAgeMs >= 0) {
        const auto idleMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - _lastNetworkActivityAt).count();
        if (idleMs >= _idleConnectionCacheMaxAgeMs) {
            // Avoid reusing half-open TLS keep-alive sockets closed by Nginx/NAT while idle.
            _nam->clearConnectionCache();
        }
    }

    QNetworkRequest request{attemptContext->targetUrl};
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    if (attemptContext->targetUrl.scheme() == QStringLiteral("https")) {
        auto ssl = request.sslConfiguration();
        ssl.setPeerVerifyMode(QSslSocket::VerifyPeer);
        request.setSslConfiguration(ssl);
    }

    // Inject end-to-end tracing operationID (millisecond timestamp)
    if (attemptContext->creationEncryption.has_value())
        request.setRawHeader("X-Meeting-E2EE-Required", *attemptContext->creationEncryption ? "true" : "false");
    request.setRawHeader("operationID", attemptContext->opId.toUtf8());

    // Inject auth token
    if (attemptContext->authenticated && !attemptContext->authToken.isEmpty()) {
        request.setRawHeader("token", attemptContext->authToken);
    }

    if (_transferTimeoutMs > 0) {
        request.setTransferTimeout(_transferTimeoutMs);
    }

    ++_inFlightRequests;
    QNetworkReply *reply = _nam->post(request, attemptContext->postData);
    constexpr qint64 kMaxHttpResponseBytes = 4 * 1024 * 1024;
    auto responseBuffer = std::make_shared<QByteArray>();
    auto responseTooLarge = std::make_shared<bool>(false);
    const auto drainBounded = [reply, responseBuffer, responseTooLarge]() {
        if (*responseTooLarge) {
            return;
        }
        while (reply->bytesAvailable() > 0) {
            const qint64 remaining = kMaxHttpResponseBytes - responseBuffer->size();
            if (remaining <= 0) {
                *responseTooLarge = true;
                responseBuffer->clear();
                responseBuffer->squeeze();
                reply->abort();
                return;
            }
            const QByteArray chunk = reply->read(remaining + 1);
            if (chunk.isEmpty()) {
                break;
            }
            if (chunk.size() > remaining) {
                *responseTooLarge = true;
                responseBuffer->clear();
                responseBuffer->squeeze();
                reply->abort();
                return;
            }
            responseBuffer->append(chunk);
        }
    };
    connect(reply, &QNetworkReply::readyRead, this, drainBounded);
    const QPointer<OpenMeetingHttpClient> self(this);
    const auto isCurrent = [self, attemptContext] {
        return self && self->_authRevision == attemptContext->revision &&
            self->_baseUrl == attemptContext->service &&
            (!attemptContext->authenticated || self->_authStateRevision == attemptContext->stateRevision);
    };
    const auto rejectCredential = [self, attemptContext, isCurrent](const HttpError &error) {
        if (!isCurrent() || !attemptContext->authenticated || attemptContext->authToken.isEmpty() ||
            error.failureLayer != HttpFailureLayer::Business || !error.isTokenExpired()) return;
        const auto rejection = cohavora::auth::ClassifyCredentialRejectionV2(
            error.httpStatus, error.businessCode != 0 ? error.businessCode : error.code, {});
        if (rejection == cohavora::auth::CredentialRejectionV2::None ||
            rejection == cohavora::auth::CredentialRejectionV2::TransientBackendUnavailable) {
            return;
        }
        self->_lastRejectedStateRevision = attemptContext->stateRevision;
        self->_lastRejectedService = attemptContext->service;
        emit self->credentialRejected(error.code);
        if (self) emit self->tokenExpired();
    };
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, attemptContext, attempt, isCurrent, rejectCredential, drainBounded, responseBuffer, responseTooLarge]() {
        reply->deleteLater();
        if (_inFlightRequests > 0) {
            --_inFlightRequests;
        }
        _lastNetworkActivityAt = std::chrono::steady_clock::now();
        _hasNetworkActivity = true;
        drainBounded();
        const bool sameRejectedSession = attemptContext->authenticated &&
            _token.isEmpty() &&
            _lastRejectedStateRevision.has_value() &&
            *_lastRejectedStateRevision == attemptContext->stateRevision &&
            _lastRejectedService == attemptContext->service;
        if (!attemptContext->allowStaleResponse && !isCurrent() && !sameRejectedSession) {
            attemptContext->finish(false, QJsonValue(), supersededRequest());
            return;
        }

        HttpError err;
        int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        err.httpStatus = httpStatus;
        err.networkError = static_cast<int>(reply->error());
        if (*responseTooLarge) {
            err.code = static_cast<int>(ErrorCode::NetworkError);
            err.failureLayer = HttpFailureLayer::Http;
            err.message = QCoreApplication::translate("MeetingUI", "The server response exceeded the maximum allowed size.");
            attemptContext->finish(false, QJsonValue(), err);
            return;
        }
        QByteArray responseData = std::move(*responseBuffer);

        if (httpStatus >= 300 && httpStatus < 400) {
            err.code = static_cast<int>(ErrorCode::RedirectRejected);
            err.failureLayer = HttpFailureLayer::Http;
            err.message = QCoreApplication::translate("MeetingUI", "The server returned a disallowed redirect.");
            attemptContext->finish(false, QJsonValue(), err);
            return;
        }

        // Check first whether the response body contains a JSON business error from the server (even when HTTP status != 200)
        QJsonParseError parseErr;
        QJsonDocument doc = QJsonDocument::fromJson(responseData, &parseErr);
        if (parseErr.error == QJsonParseError::NoError && doc.isObject()) {
            QJsonObject root = doc.object();
            const QJsonValue errCodeVal = root.value(QStringLiteral("errCode"));
            const bool hasErrCode = errCodeVal.isDouble();
            const int errCode = hasErrCode ? errCodeVal.toInt(-1) : -1;
            if (hasErrCode) {
                err.businessCode = errCode;
            }
            QString errMsg = root.value("errMsg").toString();
            QJsonValue dataVal = root.value("data");

            if (hasErrCode && errCode == 0 && reply->error() == QNetworkReply::NoError) {
                if (!attemptContext->allowStaleResponse && !isCurrent()) {
                    attemptContext->finish(false, QJsonValue(), supersededRequest());
                    return;
                }
                err.code = 0;
                attemptContext->finish(true, dataVal, err);
                return;
            } else if (hasErrCode || !errMsg.isEmpty()) {
                err.code = hasErrCode ? errCode : static_cast<int>(ErrorCode::NetworkError);
                err.message = errMsg;
                err.failureLayer = hasErrCode
                    ? HttpFailureLayer::Business : HttpFailureLayer::Network;
                if (tryHandleRecoverableTokenExpiry(attemptContext, err, dataVal, isCurrent)) {
                    return;
                }
                rejectCredential(err);
                attemptContext->finish(false, dataVal, err);
                return;
            }
        }

        // Handle network/gateway/protocol layer errors
        if (reply->error() != QNetworkReply::NoError) {
            err.code = static_cast<int>(ErrorCode::NetworkError);
            err.failureLayer = HttpFailureLayer::Network;
            if (httpStatus == 401 &&
                tryHandleRecoverableTokenExpiry(attemptContext, err, QJsonValue(), isCurrent)) {
                return;
            }
            const QString rawErr = reply->errorString();
            if (httpStatus == 502 || rawErr.contains("Bad Gateway", Qt::CaseInsensitive)) {
                err.message = QCoreApplication::translate("MeetingUI", "502 Bad Gateway: The Cohavora business server is unavailable. Check the server process status.");
            } else if (httpStatus == 504 || rawErr.contains("Gateway Timeout", Qt::CaseInsensitive)) {
                err.message = QCoreApplication::translate("MeetingUI", "504 Gateway Timeout: Check the server's network and load.");
            } else if (httpStatus == 404 || rawErr.contains("Not Found", Qt::CaseInsensitive)) {
                err.message = QCoreApplication::translate("MeetingUI", "404 Not Found: Check the server's routing configuration.");
            } else if (reply->error() == QNetworkReply::ConnectionRefusedError) {
                err.message = QCoreApplication::translate("MeetingUI", "Connection refused. Check the server IP address and port accessibility.");
            } else if (reply->error() == QNetworkReply::TimeoutError ||
                       reply->error() == QNetworkReply::OperationCanceledError) {
                err.message = QCoreApplication::translate("MeetingUI", "Connection timed out. Check your network and firewall or security group settings.");
            } else if (reply->error() == QNetworkReply::RemoteHostClosedError || rawErr.contains("Connection closed", Qt::CaseInsensitive)) {
                err.message = QCoreApplication::translate("MeetingUI", "The server connection was interrupted. Check the HTTPS service.");
            } else if (reply->error() == QNetworkReply::HostNotFoundError) {
                err.message = QCoreApplication::translate("MeetingUI", "Server hostname could not be resolved. Check the server address.");
            } else if (reply->error() == QNetworkReply::SslHandshakeFailedError) {
                err.message = QCoreApplication::translate("MeetingUI", "TLS handshake failed. Check the server certificate configuration.");
            } else if (reply->error() == QNetworkReply::ProxyConnectionRefusedError ||
                       reply->error() == QNetworkReply::ProxyConnectionClosedError ||
                       reply->error() == QNetworkReply::ProxyNotFoundError ||
                       reply->error() == QNetworkReply::ProxyTimeoutError ||
                       reply->error() == QNetworkReply::ProxyAuthenticationRequiredError ||
                       reply->error() == QNetworkReply::UnknownProxyError) {
                err.message = QCoreApplication::translate("MeetingUI", "Proxy connection failed. Check your network proxy settings.");
            } else if (httpStatus >= 400) {
                err.message = QCoreApplication::translate("MeetingUI", "Server returned HTTP %1.").arg(httpStatus);
            } else {
                err.message = QCoreApplication::translate("MeetingUI", "Network request failed (code %1).").arg(static_cast<int>(reply->error()));
            }

            constexpr int kMaxAttempts = 2;
            const bool canRetry = attempt < kMaxAttempts &&
                                  attemptContext->retryable &&
                                  httpStatus == 0 &&
                                  isTransientTransportError(reply->error()) &&
                                  isCurrent();
            if (canRetry) {
                // Purge idle/dead pooled sockets so the retry establishes a clean connection.
                if (reply->error() != QNetworkReply::RemoteHostClosedError) {
                    _nam->clearConnectionCache();
                }
                const int delayMs = _retryDelayMs > 0 ? _retryDelayMs : 0;
                QTimer::singleShot(delayMs, this, [this, attemptContext, attempt, isCurrent]() {
                    if (!isCurrent()) {
                        attemptContext->finish(false, QJsonValue(), supersededRequest());
                        return;
                    }
                    sendPostAttempt(attemptContext, attempt + 1);
                });
                return;
            }

            attemptContext->finish(false, QJsonValue(), err);
            return;
        }

        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            err.code = static_cast<int>(ErrorCode::ParseError);
            err.failureLayer = HttpFailureLayer::Parse;
            err.message = "Failed to parse response JSON: " + parseErr.errorString();
            attemptContext->finish(false, QJsonValue(), err);
            return;
        }

        err.code = static_cast<int>(ErrorCode::ParseError);
        err.failureLayer = HttpFailureLayer::Parse;
        err.message = QCoreApplication::translate("MeetingUI", "The server response is missing the status code.");
        attemptContext->finish(false, QJsonValue(), err);
    });
}

// -------------------------------------------------------------
// Business API implementations
// -------------------------------------------------------------

void OpenMeetingHttpClient::login(const QString &account, const QString &password, ResultCallback<UserInfo> callback) {
    if (rejectInvalidCredentials(this, account, password, callback)) return;
    const auto revision = ++_authRevision;
    const QPointer<OpenMeetingHttpClient> self(this);
    requestLogin(account, password, [self, revision, callback](bool ok, const UserInfo &user, const HttpError &err) {
        auto superseded = [&] {
            auto error = err;
            error.code = static_cast<int>(ErrorCode::UnknownError);
            error.message = QCoreApplication::translate("MeetingUI", "This sign-in attempt was canceled. Please sign in again.");
            if (callback) callback(false, UserInfo{}, error);
        };
        if (!self || self->_authRevision != revision) {
            superseded();
            return;
        }
        if (!ok) {
            if (callback) callback(false, UserInfo{}, err);
            return;
        }
        self->setCurrentUser(user);
        const auto committedRevision = self->_authRevision;
        emit self->userLoggedIn(user);
        if (!self || self->_authRevision != committedRevision) {
            superseded();
            return;
        }
        if (callback) callback(true, user, err);
    });
}

void OpenMeetingHttpClient::requestLogin(const QString &account, const QString &password, ResultCallback<UserInfo> callback) {
    requestLogin(account, password, LoginClientMetadata{}, std::move(callback));
}

void OpenMeetingHttpClient::requestLogin(const QString &account,
                                         const QString &password,
                                         const LoginClientMetadata &metadata,
                                         ResultCallback<UserInfo> callback) {
    if (rejectInvalidCredentials(this, account, password, callback)) return;
    QJsonObject body;
    body["account"] = account;
    body["password"] = password;
    // SessionManager supplies the persistent identity. Standalone HTTP clients own an ephemeral one.
    if (metadata.deviceId.trimmed().isEmpty() && _standaloneDeviceId.isEmpty()) {
        _standaloneDeviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    body["deviceID"] = metadata.deviceId.trimmed().isEmpty() ? _standaloneDeviceId : metadata.deviceId;
    body["platform"] = metadata.platform.trimmed().isEmpty()
        ? LoginClientMetadata::desktopPlatformName() : metadata.platform;
    if (!metadata.deviceName.isEmpty()) body["deviceName"] = metadata.deviceName;
    if (!metadata.appVersion.isEmpty()) body["appVersion"] = metadata.appVersion;

    sendPost("/user/login", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, UserInfo{}, err);
            return;
        }
        if (!data.isObject()) {
            auto error = parseError(err, QCoreApplication::translate(
                "MeetingUI", "The sign-in response contains invalid data."));
            if (callback) callback(false, UserInfo{}, error);
            return;
        }
        const auto user = UserInfo::fromJson(data.toObject());
        if (user.token.trimmed().isEmpty() || user.userId.trimmed().isEmpty() ||
            user.refreshToken.trimmed().isEmpty() || user.sessionId.trimmed().isEmpty()) {
            if (callback) callback(false, UserInfo{}, parseError(err, QCoreApplication::translate(
                "MeetingUI", "The sign-in response is missing required credentials.")));
            return;
        }
        if (callback) callback(true, user, err);
    }, false);
}

void OpenMeetingHttpClient::guestLogin(const QString &nickname, ResultCallback<UserInfo> callback) {
    const auto revision = ++_authRevision;
    const QPointer<OpenMeetingHttpClient> self(this);
    requestGuestLogin(nickname, LoginClientMetadata{}, [self, revision, callback](bool ok, const UserInfo &user, const HttpError &err) {
        auto superseded = [&] {
            auto error = err;
            error.code = static_cast<int>(ErrorCode::UnknownError);
            error.message = QCoreApplication::translate("MeetingUI", "This sign-in attempt was canceled. Please sign in again.");
            if (callback) callback(false, UserInfo{}, error);
        };
        if (!self || self->_authRevision != revision) {
            superseded();
            return;
        }
        if (!ok) {
            if (callback) callback(false, UserInfo{}, err);
            return;
        }
        self->setCurrentUser(user);
        const auto committedRevision = self->_authRevision;
        emit self->userLoggedIn(user);
        if (!self || self->_authRevision != committedRevision) {
            superseded();
            return;
        }
        if (callback) callback(true, user, err);
    });
}

void OpenMeetingHttpClient::requestGuestLogin(const QString &nickname,
                                              const LoginClientMetadata &metadata,
                                              ResultCallback<UserInfo> callback) {
    QJsonObject body;
    const QString trimmedNick = nickname.trimmed();
    body["nickname"] = trimmedNick.isEmpty() ? QStringLiteral("Guest") : trimmedNick;
    if (metadata.deviceId.trimmed().isEmpty() && _standaloneDeviceId.isEmpty()) {
        _standaloneDeviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    body["deviceID"] = metadata.deviceId.trimmed().isEmpty() ? _standaloneDeviceId : metadata.deviceId;
    body["platform"] = metadata.platform.trimmed().isEmpty()
        ? LoginClientMetadata::desktopPlatformName() : metadata.platform;
    if (!metadata.deviceName.isEmpty()) body["deviceName"] = metadata.deviceName;
    if (!metadata.appVersion.isEmpty()) body["appVersion"] = metadata.appVersion;

    sendPost("/user/guest_login", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, UserInfo{}, err);
            return;
        }
        if (!data.isObject()) {
            auto error = parseError(err, QCoreApplication::translate(
                "MeetingUI", "The sign-in response contains invalid data."));
            if (callback) callback(false, UserInfo{}, error);
            return;
        }
        const auto user = UserInfo::fromJson(data.toObject());
        if (user.token.trimmed().isEmpty() || user.userId.trimmed().isEmpty() ||
            user.refreshToken.trimmed().isEmpty() || user.sessionId.trimmed().isEmpty()) {
            if (callback) callback(false, UserInfo{}, parseError(err, QCoreApplication::translate(
                "MeetingUI", "The sign-in response is missing required credentials.")));
            return;
        }
        if (callback) callback(true, user, err);
    }, false);
}

void OpenMeetingHttpClient::registerUser(const QString &account, const QString &password,
        const QString &nickname, ResultCallback<UserInfo> callback, const QString &registrationBaseUrl) {
    if (rejectInvalidCredentials(this, account, password, callback)) return;
    QJsonObject body;
    body["account"] = account;
    body["password"] = password;
    body["nickname"] = nickname.isEmpty() ? account : nickname;

    // /user/register only imports meeting identities; it does not store account passwords.
    // Keep registration anonymous and leave the meeting/login endpoint and its auth state intact.
    sendPostToEndpoint(registrationBaseUrl.isEmpty() ? _baseUrl : registrationBaseUrl,
        "/admin/user/register", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, UserInfo{}, err);
            return;
        }
        UserInfo user;
        if (data.isObject()) {
            user = UserInfo::fromJson(data.toObject());
        }
        if (callback) callback(true, user, err);
    }, false);
}

void OpenMeetingHttpClient::logout(ResultCallback<bool> callback) {
    const auto revision = ++_authRevision;
    const auto stateRevision = _authStateRevision;
    const QPointer<OpenMeetingHttpClient> self(this);
    requestLogout([self, revision, stateRevision, callback](bool ok, bool result, const HttpError &err) {
        if (self && self->_authStateRevision == stateRevision) {
            // A newer login request alone has not replaced the old account.
            // Clear that account without cancelling the newer pending login.
            if (self->_authRevision == revision) ++self->_authRevision;
            self->commitCurrentUser({});
            emit self->userLoggedOut();
        }
        if (callback) callback(ok, result, err);
    });
}

void OpenMeetingHttpClient::requestLogout(ResultCallback<bool> callback) {
    QJsonObject body;
    body["userID"] = _currentUser.userId;

    // The session owner clears local authentication synchronously. This
    // response may belong to an account that has already been replaced.
    sendPost("/user/logout", body, [callback](bool ok, const QJsonValue &, const HttpError &err) {
        if (callback) callback(ok, ok, err);
    });
}

void OpenMeetingHttpClient::refreshToken(const QString &refreshToken,
                                         const QString &deviceId,
                                         const QString &platform,
                                         ResultCallback<RefreshTokenResult> callback) {
    QJsonObject body;
    body[QStringLiteral("refreshToken")] = refreshToken;
    body[QStringLiteral("deviceID")] = deviceId;
    body[QStringLiteral("platform")] = platform;

    sendPost(QStringLiteral("/user/refresh_token"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, RefreshTokenResult{}, err);
                return;
            }
            const auto result = RefreshTokenResult::fromJson(data.toObject());
            if (result.accessToken.trimmed().isEmpty() || result.refreshToken.trimmed().isEmpty() ||
                result.sessionId.trimmed().isEmpty()) {
                auto error = parseError(err, QCoreApplication::translate(
                    "MeetingUI", "The token refresh response contains invalid data."));
                if (callback) callback(false, RefreshTokenResult{}, error);
                return;
            }
            if (callback) callback(true, result, err);
        }, false);
}

void OpenMeetingHttpClient::listUserSessions(ResultCallback<QList<ActiveSessionInfo>> callback) {
    sendPost(QStringLiteral("/user/sessions"), QJsonObject{},
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, QList<ActiveSessionInfo>{}, err);
                return;
            }
            QList<ActiveSessionInfo> list;
            if (data.isObject()) {
                const auto arr = data.toObject().value(QStringLiteral("sessions")).toArray();
                list.reserve(arr.size());
                for (const auto &item : arr) {
                    if (item.isObject()) {
                        list.append(ActiveSessionInfo::fromJson(item.toObject()));
                    }
                }
            }
            if (callback) callback(true, list, err);
        });
}

void OpenMeetingHttpClient::revokeSession(const QString &sessionId, ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("sessionID")] = sessionId;
    sendPost(QStringLiteral("/user/revoke_session"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            const bool revoked = ok && (!data.isObject() || data.toObject().value(QStringLiteral("revoked")).toBool(true));
            if (callback) callback(ok, revoked, err);
        });
}

void OpenMeetingHttpClient::createImmediateMeeting(
    const QString &title,
    int durationSeconds,
    ResultCallback<LiveKitAuthInfo> callback,
    HttpRequestContext context) {

    QJsonObject definedInfo;
    definedInfo["title"] = title;
    definedInfo["scheduledTime"] = QDateTime::currentSecsSinceEpoch();
    definedInfo["meetingDuration"] = durationSeconds;
    definedInfo["password"] = "";

    QJsonObject setting;
    setting["canParticipantsEnableCamera"] = true;
    setting["canParticipantsShareScreen"] = true;
    setting["canParticipantsUnmuteMicrophone"] = true;
    // Quick meetings allow each client to apply its persisted camera preference.
    setting["disableCameraOnJoin"] = false;
    setting["disableMicrophoneOnJoin"] = false;

    QJsonObject body;
    body["creatorUserID"] = _currentUser.userId;
    body["creatorDefinedMeetingInfo"] = definedInfo;
    body["setting"] = setting;

    sendPost("/meeting/create_immediate_meeting", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok || !data.isObject()) {
            if (callback) callback(false, LiveKitAuthInfo{}, err);
            return;
        }

        QJsonObject root = data.toObject();
        QJsonObject liveKit = root.value("liveKit").toObject();
        LiveKitAuthInfo auth;
        const auto policy = root.value(QStringLiteral("e2eeRequired"));
        if (policy.isBool()) auth.e2eeRequired = policy.toBool();
        auth.url = liveKit.value("url").toString();
        auth.token = liveKit.value("token").toString();

        QJsonObject detailObj = root.value("detail").toObject();
        QJsonObject infoObj = detailObj.value("info").toObject();
        QJsonObject sysGenObj = infoObj.value("systemGenerated").toObject();
        auth.meetingId = sysGenObj.value("meetingID").toString();
        if (auth.meetingId.isEmpty()) {
            if (callback) callback(false, LiveKitAuthInfo{}, parseError(err, QStringLiteral("Missing meeting ID")));
            return;
        }

        if (callback) callback(true, auth, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::joinMeeting(const QString &meetingId, const QString &password,
                                        ResultCallback<bool> callback, HttpRequestContext context) {
    QJsonObject body;
    body["userID"] = _currentUser.userId;
    body["meetingID"] = meetingId;
    if (!password.isEmpty()) {
        body["password"] = password;
    }

    sendPost("/meeting/join_meeting", body, [callback](bool ok, const QJsonValue &, const HttpError &err) {
        if (callback) callback(ok, ok, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::joinMeetingWithCredentials(const QString &meetingId, const QString &password,
                                                       ResultCallback<LiveKitAuthInfo> callback,
                                                       HttpRequestContext context) {
    QJsonObject body;
    body["userID"] = _currentUser.userId;
    body["meetingID"] = meetingId;
    if (!password.isEmpty()) {
        body["password"] = password;
    }

    sendPost("/meeting/join_meeting", body, [callback, meetingId](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, LiveKitAuthInfo{}, err);
            return;
        }
        LiveKitAuthInfo auth;
        auth.meetingId = meetingId;
        if (data.isObject()) {
            const QJsonObject root = data.toObject();
            const auto policy = root.value(QStringLiteral("e2eeRequired"));
            if (policy.isBool()) {
                auth.e2eeRequired = policy.toBool();
            }
            const QString resolvedMeetingId = root.value(QStringLiteral("meetingID")).toString();
            if (!resolvedMeetingId.isEmpty()) {
                auth.meetingId = resolvedMeetingId;
            }
            const QJsonObject liveKit = root.value(QStringLiteral("liveKit")).toObject();
            auth.url = liveKit.value(QStringLiteral("url")).toString();
            auth.token = liveKit.value(QStringLiteral("token")).toString();
        }
        if (callback) callback(true, auth, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::getMeetingToken(const QString &meetingId,
                                            ResultCallback<LiveKitAuthInfo> callback,
                                            HttpRequestContext context) {
    QJsonObject body;
    body["meetingID"] = meetingId;
    body["userID"] = _currentUser.userId;

    sendPost("/meeting/get_meeting_token", body, [callback, meetingId](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok || !data.isObject()) {
            if (callback) callback(false, LiveKitAuthInfo{}, err);
            return;
        }
        QJsonObject root = data.toObject();
        QJsonObject liveKit = root.value("liveKit").toObject();
        LiveKitAuthInfo auth;
        const auto policy = root.value(QStringLiteral("e2eeRequired"));
        if (policy.isBool()) auth.e2eeRequired = policy.toBool();
        auth.url = liveKit.value("url").toString();
        auth.token = liveKit.value("token").toString();
        auth.meetingId = root.value("meetingID").toString();
        if (auth.meetingId.isEmpty()) {
            auth.meetingId = meetingId;
        }

        if (callback) callback(true, auth, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::getMeetings(
        const std::vector<MeetingStatus> &statusList, ResultCallback<MeetingList> callback) {
    QJsonObject body;
    body["userID"] = _currentUser.userId;

    QJsonArray arr;
    for (const auto status : statusList) {
        const auto wire = meetingStatusToWire(status);
        if (!wire.isEmpty()) arr.append(wire);
    }
    body["status"] = arr;

    sendPost("/meeting/get_meetings", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, MeetingList{}, err);
            return;
        }
        if (!data.isObject()) {
            if (callback) callback(false, MeetingList{},
                parseError(err, QStringLiteral("Meeting list response data is not an object.")));
            return;
        }
        MeetingList meetings;
        QString message;
        if (!parseMeetingList(data.toObject().value(QStringLiteral("meetingDetails")),
                              &meetings, &message)) {
            if (callback) callback(false, MeetingList{}, parseError(err, message));
            return;
        }
        if (callback) callback(true, meetings, err);
    });
}

void OpenMeetingHttpClient::getMeetingInfo(
        const QString &meetingId, ResultCallback<MeetingCatalogDetail> callback) {
    QJsonObject body;
    body["userID"] = _currentUser.userId;
    body["meetingID"] = meetingId;

    sendPost("/meeting/get_meeting", body, [callback](bool ok, const QJsonValue &data, const HttpError &err) {
        if (!ok) {
            if (callback) callback(false, MeetingCatalogDetail{}, err);
            return;
        }
        if (!data.isObject() || !data.toObject().value(QStringLiteral("meetingDetail")).isObject()) {
            if (callback) callback(false, MeetingCatalogDetail{},
                parseError(err, QStringLiteral("Meeting detail response structure is invalid.")));
            return;
        }
        MeetingCatalogDetail detail;
        QString message;
        if (!parseMeetingCatalogDetail(
                data.toObject().value(QStringLiteral("meetingDetail")).toObject(), &detail, &message)) {
            if (callback) callback(false, MeetingCatalogDetail{}, parseError(err, message));
            return;
        }
        if (callback) callback(true, detail, err);
    });
}

void OpenMeetingHttpClient::bookMeeting(
        const MeetingBookingRequest &request, ResultCallback<MeetingCatalogDetail> callback) {
    QString message;
    if (!validateMeetingBookingRequest(request, &message) || _currentUser.userId.isEmpty()) {
        if (_currentUser.userId.isEmpty()) message = QStringLiteral("Current user is missing.");
        const auto error = parseError({}, message);
        QTimer::singleShot(0, this, [callback, error] {
            if (callback) callback(false, MeetingCatalogDetail{}, error);
        });
        return;
    }
    HttpRequestContext context;
    context.creationEncryption = request.e2eeRequired;
    const auto body = meetingBookingToJson(request, _currentUser.userId);
    sendPost("/meeting/book_meeting", body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, MeetingCatalogDetail{}, err);
                return;
            }
            if (!data.isObject() || !data.toObject().value(QStringLiteral("detail")).isObject()) {
                if (callback) callback(false, MeetingCatalogDetail{},
                    parseError(err, QStringLiteral("Booked meeting response structure is invalid.")));
                return;
            }
            MeetingCatalogDetail detail;
            QString message;
            if (!parseMeetingCatalogDetail(
                    data.toObject().value(QStringLiteral("detail")).toObject(), &detail, &message)) {
                if (callback) callback(false, MeetingCatalogDetail{}, parseError(err, message));
                return;
            }
            if (!detail.record.e2eeRequired.has_value()) {
                const auto topLevelE2ee = data.toObject().value(QStringLiteral("e2eeRequired"));
                if (topLevelE2ee.isBool()) {
                    detail.record.e2eeRequired = topLevelE2ee.toBool();
                }
            }
            if (callback) callback(true, detail, err);
        },
        true,
        context);
}

void OpenMeetingHttpClient::updateMeeting(
        const MeetingUpdateRequest &request, ResultCallback<bool> callback) {
    QString message;
    if (!validateMeetingUpdateRequest(request, &message) || _currentUser.userId.isEmpty()) {
        if (_currentUser.userId.isEmpty()) message = QStringLiteral("Current user is missing.");
        const auto error = parseError({}, message);
        QTimer::singleShot(0, this, [callback, error] {
            if (callback) callback(false, false, error);
        });
        return;
    }
    const auto body = meetingUpdateToJson(request, _currentUser.userId);
    sendPost("/meeting/update_meeting", body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::cancelMeeting(
        const QString &meetingId, ResultCallback<bool> callback) {
    if (meetingId.isEmpty() || _currentUser.userId.isEmpty()) {
        const auto error = parseError({}, meetingId.isEmpty()
            ? QStringLiteral("Meeting ID is empty.") : QStringLiteral("Current user is missing."));
        QTimer::singleShot(0, this, [callback, error] {
            if (callback) callback(false, false, error);
        });
        return;
    }
    QJsonObject body;
    body["meetingID"] = meetingId;
    body["userID"] = _currentUser.userId;
    body["endType"] = 0;
    sendPost("/meeting/end_meeting", body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::leaveMeeting(const QString &meetingId,
                                         ResultCallback<bool> callback,
                                         HttpRequestContext context) {
    QJsonObject body;
    body["meetingID"] = meetingId;
    body["userID"] = _currentUser.userId;

    sendPost("/meeting/leave_meeting", body, [callback](bool ok, const QJsonValue &, const HttpError &err) {
        if (callback) callback(ok, ok, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::endMeeting(const QString &meetingId,
                                       ResultCallback<bool> callback,
                                       HttpRequestContext context) {
    QJsonObject body;
    body["meetingID"] = meetingId;
    body["userID"] = _currentUser.userId;
    body["endType"] = 1; // EndType

    sendPost("/meeting/end_meeting", body, [callback](bool ok, const QJsonValue &, const HttpError &err) {
        if (callback) callback(ok, ok, err);
    }, true, std::move(context));
}

void OpenMeetingHttpClient::removeMeetingParticipant(const QString &meetingId, const QString &participantId,
                                                      ResultCallback<bool> callback, HttpRequestContext context) {
    const QJsonObject body{
        {"meetingID", meetingId},
        {"userID", _currentUser.userId},
        {"participantUserIDs", QJsonArray{participantId}},
    };
    sendPost("/meeting/remove_participants", body,
        [callback, participantId](bool ok, const QJsonValue &data, const HttpError &err) {
            const bool removed = ok && data.toObject().value("successUserIDList").toArray().contains(participantId);
            if (callback) callback(removed, removed, err);
        }, true, std::move(context));
}

void OpenMeetingHttpClient::setMeetingHost(const QString &meetingId, const QString &hostUserId,
                                          ResultCallback<bool> callback, HttpRequestContext context) {
    QJsonObject body;
    body["meetingID"] = meetingId;
    body["userID"] = _currentUser.userId;
    body["hostUserID"] = hostUserId;
    sendPost("/meeting/set_meeting_host_info", body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        }, true, std::move(context));
}

namespace {

ExistingRoomAgentInfo parseExistingAgentInfo(const QJsonObject &obj) {
    ExistingRoomAgentInfo info;
    info.identity = obj.value(QStringLiteral("identity")).toString();
    info.name = obj.value(QStringLiteral("name")).toString();
    info.ownerUserId = obj.value(QStringLiteral("ownerUserID")).toString();
    info.role = obj.value(QStringLiteral("role")).toString();
    info.state = obj.value(QStringLiteral("state")).toString();
    info.targetLanguage = obj.value(QStringLiteral("targetLanguage")).toString();
    return info;
}

} // namespace

void OpenMeetingHttpClient::requestMeetingAgentToken(const MeetingAgentTokenRequest &request,
                                                     ResultCallback<MeetingAgentTokenResponse> callback,
                                                     HttpRequestContext context) {
    QJsonObject body;
    body[QStringLiteral("meetingID")] = request.meetingId;
    body[QStringLiteral("userID")] = _currentUser.userId;
    body[QStringLiteral("role")] = request.role.trimmed().isEmpty()
        ? QStringLiteral("translator")
        : request.role.trimmed();
    if (!request.displayName.trimmed().isEmpty()) {
        body[QStringLiteral("displayName")] = request.displayName.trimmed();
    }
    if (!request.sourceLanguage.trimmed().isEmpty()) {
        body[QStringLiteral("sourceLanguage")] = request.sourceLanguage.trimmed();
    }
    if (!request.targetLanguage.trimmed().isEmpty()) {
        body[QStringLiteral("targetLanguage")] = request.targetLanguage.trimmed();
    }
    body[QStringLiteral("forceTakeover")] = request.forceTakeover;

    const QString meetingId = request.meetingId;
    sendPost(QStringLiteral("/meeting/request_agent_token"), body,
        [callback, meetingId](bool ok, const QJsonValue &data, const HttpError &err) {
            MeetingAgentTokenResponse resp;
            resp.meetingId = meetingId;
            if (!ok && err.businessCode == kMeetingAgentAlreadyOnlineCode) {
                resp.conflict = true;
                if (data.isObject()) {
                    const QJsonObject root = data.toObject();
                    if (!root.value(QStringLiteral("meetingID")).toString().isEmpty()) {
                        resp.meetingId = root.value(QStringLiteral("meetingID")).toString();
                    }
                    const QJsonValue existingVal = root.value(QStringLiteral("existingAgent"));
                    if (existingVal.isObject()) {
                        resp.existingAgent = parseExistingAgentInfo(existingVal.toObject());
                    }
                }
                if (callback) callback(true, resp, HttpError{});
                return;
            }
            if (!ok || !data.isObject()) {
                if (callback) callback(false, resp, err);
                return;
            }
            const QJsonObject root = data.toObject();
            if (!root.value(QStringLiteral("meetingID")).toString().isEmpty()) {
                resp.meetingId = root.value(QStringLiteral("meetingID")).toString();
            }
            resp.conflict = root.value(QStringLiteral("conflict")).toBool(false);
            if (resp.conflict) {
                const QJsonValue existingVal = root.value(QStringLiteral("existingAgent"));
                if (existingVal.isObject()) {
                    resp.existingAgent = parseExistingAgentInfo(existingVal.toObject());
                }
                if (callback) callback(true, resp, HttpError{});
                return;
            }
            resp.agentIdentity = root.value(QStringLiteral("agentIdentity")).toString();
            resp.expiresAtSeconds = static_cast<qint64>(root.value(QStringLiteral("expiresAtSeconds")).toDouble(0));
            resp.replacedAgentIdentity = root.value(QStringLiteral("replacedAgentIdentity")).toString();
            const QJsonObject liveKit = root.value(QStringLiteral("liveKit")).toObject();
            resp.liveKit.url = liveKit.value(QStringLiteral("url")).toString();
            resp.liveKit.token = liveKit.value(QStringLiteral("token")).toString();
            resp.liveKit.meetingId = resp.meetingId;
            if (callback) callback(true, resp, err);
        }, true, std::move(context));
}

void OpenMeetingHttpClient::getMeetingAgentStatus(const QString &meetingId,
                                                  ResultCallback<RoomAgentStatusResponse> callback,
                                                  HttpRequestContext context) {
    QJsonObject body;
    body[QStringLiteral("meetingID")] = meetingId;
    body[QStringLiteral("userID")] = _currentUser.userId;

    sendPost(QStringLiteral("/meeting/get_agent_status"), body,
        [callback, meetingId](bool ok, const QJsonValue &data, const HttpError &err) {
            RoomAgentStatusResponse resp;
            resp.meetingId = meetingId;
            if (!ok || !data.isObject()) {
                if (callback) callback(false, resp, err);
                return;
            }
            const QJsonObject root = data.toObject();
            if (!root.value(QStringLiteral("meetingID")).toString().isEmpty()) {
                resp.meetingId = root.value(QStringLiteral("meetingID")).toString();
            }
            resp.hasOnlineAgent = root.value(QStringLiteral("hasOnlineAgent")).toBool(false);
            const QJsonArray arr = root.value(QStringLiteral("agents")).toArray();
            for (const QJsonValue &val : arr) {
                if (val.isObject()) {
                    resp.agents.push_back(parseExistingAgentInfo(val.toObject()));
                }
            }
            if (callback) callback(true, resp, err);
        }, true, std::move(context));
}

void OpenMeetingHttpClient::getUserProfile(const QString &targetUserId,
                                           ResultCallback<UserProfileResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("targetUserID")] = targetUserId;
    sendPost(QStringLiteral("/user/get_profile"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, UserProfileResponse{}, err);
                return;
            }
            if (callback) callback(true, parseUserProfileResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::updateUserProfile(const std::optional<QString> &nickname,
                                              const std::optional<QString> &signature,
                                              const std::optional<QString> &email,
                                              const std::optional<QString> &phone,
                                              ResultCallback<UserProfile> callback) {
    QJsonObject body;
    if (nickname) body[QStringLiteral("nickname")] = *nickname;
    if (signature) body[QStringLiteral("signature")] = *signature;
    if (email) body[QStringLiteral("email")] = *email;
    if (phone) body[QStringLiteral("phone")] = *phone;
    sendPost(QStringLiteral("/user/update_profile"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, UserProfile{}, err);
                return;
            }
            const auto root = data.toObject();
            const auto profObj = root.value(QStringLiteral("profile")).toObject();
            if (callback) callback(true, parseUserProfile(profObj), err);
        });
}

void OpenMeetingHttpClient::updateUserPassword(const QString &currentPassword,
                                               const QString &newPassword,
                                               ResultCallback<bool> callback) {
    if (!isLoggedIn() || _currentUser.userId.trimmed().isEmpty()) {
        HttpError error;
        error.code = static_cast<int>(ErrorCode::InvalidCredentials);
        error.failureLayer = HttpFailureLayer::Policy;
        error.message = QCoreApplication::translate("MeetingUI", "You must be signed in with a standard account to change the password.");
        QTimer::singleShot(0, this, [callback = std::move(callback), error]() {
            if (callback) callback(false, false, error);
        });
        return;
    }
    const auto validation = validatePasswordUpdate(currentPassword, newPassword, newPassword);
    if (validation != PasswordUpdateValidationError::None) {
        HttpError error;
        error.code = static_cast<int>(ErrorCode::InvalidCredentials);
        error.failureLayer = HttpFailureLayer::Policy;
        error.message = passwordUpdateValidationMessage(validation);
        QTimer::singleShot(0, this, [callback = std::move(callback), error]() {
            if (callback) callback(false, false, error);
        });
        return;
    }
    QJsonObject body;
    body[QStringLiteral("userID")] = _currentUser.userId;
    body[QStringLiteral("currentPassword")] = currentPassword;
    body[QStringLiteral("password")] = newPassword;
    sendPost(QStringLiteral("/user/update_user_password"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::searchDirectory(const QString &keyword, const QString &deptId,
                                            const QString &scope, qint64 offset, qint64 limit,
                                            ResultCallback<DirectorySearchResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("keyword")] = keyword;
    if (!deptId.isEmpty()) body[QStringLiteral("deptID")] = deptId;
    if (!scope.isEmpty()) body[QStringLiteral("scope")] = scope;
    body[QStringLiteral("offset")] = static_cast<double>(offset);
    body[QStringLiteral("limit")] = static_cast<double>(limit);
    sendPost(QStringLiteral("/directory/search"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, DirectorySearchResponse{}, err);
                return;
            }
            if (callback) callback(true, parseDirectorySearchResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::getOrgTree(qint64 clientVersion, ResultCallback<OrgTreeResponse> callback) {
    QJsonObject body;
    if (clientVersion > 0) body[QStringLiteral("clientVersion")] = static_cast<double>(clientVersion);
    sendPost(QStringLiteral("/directory/get_org_tree"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, OrgTreeResponse{}, err);
                return;
            }
            if (callback) callback(true, parseOrgTreeResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::getDeptMembers(const QString &deptId, qint64 offset, qint64 limit,
                                           ResultCallback<DeptMembersResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("deptID")] = deptId;
    body[QStringLiteral("offset")] = static_cast<double>(offset);
    body[QStringLiteral("limit")] = static_cast<double>(limit);
    sendPost(QStringLiteral("/directory/get_dept_members"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, DeptMembersResponse{}, err);
                return;
            }
            if (callback) callback(true, parseDeptMembersResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::syncContactSnapshot(qint64 updatedAfterMs,
                                                ResultCallback<ContactSnapshotResponse> callback) {
    QJsonObject body;
    if (updatedAfterMs > 0) body[QStringLiteral("updatedAfterMs")] = static_cast<double>(updatedAfterMs);
    sendPost(QStringLiteral("/contact/sync_snapshot"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ContactSnapshotResponse{}, err);
                return;
            }
            if (callback) callback(true, parseContactSnapshotResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::upsertContactRelation(const UpsertContactRelationRequest &request,
                                                  ResultCallback<ContactRelation> callback) {
    QJsonObject body;
    body[QStringLiteral("targetUserID")] = request.targetUserId;
    if (request.remark) body[QStringLiteral("remark")] = *request.remark;
    if (request.isFavorite) body[QStringLiteral("isFavorite")] = *request.isFavorite;
    if (request.isBlocked) body[QStringLiteral("isBlocked")] = *request.isBlocked;
    if (request.groupIds) {
        QJsonArray arr;
        for (const auto &g : *request.groupIds) arr.append(g);
        body[QStringLiteral("groupIDs")] = arr;
        body[QStringLiteral("hasGroupIDs")] = true;
    }
    sendPost(QStringLiteral("/contact/upsert_relation"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ContactRelation{}, err);
                return;
            }
            const auto root = data.toObject();
            const auto relObj = root.value(QStringLiteral("relation")).toObject();
            if (callback) callback(true, parseContactRelation(relObj), err);
        });
}

void OpenMeetingHttpClient::removeContactRelation(const QString &targetUserId, ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("targetUserID")] = targetUserId;
    sendPost(QStringLiteral("/contact/remove_relation"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::manageContactGroup(const ManageContactGroupRequest &request,
                                               ResultCallback<ManageContactGroupResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("action")] = request.action;
    if (!request.groupId.isEmpty()) body[QStringLiteral("groupID")] = request.groupId;
    if (!request.name.isEmpty()) body[QStringLiteral("name")] = request.name;
    body[QStringLiteral("sortOrder")] = request.sortOrder;
    sendPost(QStringLiteral("/contact/manage_group"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ManageContactGroupResponse{}, err);
                return;
            }
            if (callback) callback(true, parseManageContactGroupResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::sendContactRequest(const QString &toUserId, const QString &greeting,
                                               ResultCallback<SendContactRequestResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("toUserID")] = toUserId;
    if (!greeting.isEmpty()) body[QStringLiteral("greeting")] = greeting;
    sendPost(QStringLiteral("/contact/send_request"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, SendContactRequestResponse{}, err);
                return;
            }
            if (callback) callback(true, parseSendContactRequestResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::handleContactRequest(const QString &requestId, bool accept,
                                                 ResultCallback<HandleContactRequestResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("requestID")] = requestId;
    body[QStringLiteral("accept")] = accept;
    sendPost(QStringLiteral("/contact/handle_request"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, HandleContactRequestResponse{}, err);
                return;
            }
            if (callback) callback(true, parseHandleContactRequestResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::listContactRequests(qint64 limit, ResultCallback<ContactRequestsResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("limit")] = static_cast<double>(limit);
    sendPost(QStringLiteral("/contact/list_requests"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ContactRequestsResponse{}, err);
                return;
            }
            if (callback) callback(true, parseContactRequestsResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::startCall(const StartCallRequest &request, ResultCallback<CallSession> callback) {
    QJsonObject body;
    body[QStringLiteral("calleeUserID")] = request.calleeUserId;
    body[QStringLiteral("mode")] = callModeToWire(request.mode);
    body[QStringLiteral("mediaType")] = callMediaTypeToWire(request.mediaType);
    if (!request.meetingId.isEmpty()) body[QStringLiteral("meetingID")] = request.meetingId;
    if (request.e2eeRequired) body[QStringLiteral("e2eeRequired")] = true;
    if (!request.keyOffer.isEmpty()) {
        body[QStringLiteral("keyOffer")] = request.keyOffer;
        body[QStringLiteral("keyRoomSID")] = request.keyRoomSid;
    }
    sendPost(QStringLiteral("/call/start"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, CallSession{}, err);
                return;
            }
            const auto session = parseCallSession(data.toObject().value(QStringLiteral("session")).toObject());
            if (!session.supported()) {
                if (callback) callback(false, {}, parseError(err, QCoreApplication::translate("MeetingUI", "Unsupported")));
                return;
            }
            if (callback) callback(true, session, err);
        });
}

void OpenMeetingHttpClient::acceptCall(const QString &callId, ResultCallback<AcceptCallResponse> callback) {
    advanceInviteKey(callId, {}, std::move(callback));
}

void OpenMeetingHttpClient::advanceInviteKey(const QString &callId, QJsonObject body,
                                             ResultCallback<AcceptCallResponse> callback) {
    body[QStringLiteral("callID")] = callId;
    sendPost(QStringLiteral("/call/accept"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, AcceptCallResponse{}, err);
                return;
            }
            if (callback) callback(true, parseAcceptCallResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::rejectCall(const QString &callId, const QString &reason, ResultCallback<QString> callback) {
    QJsonObject body;
    body[QStringLiteral("callID")] = callId;
    if (!reason.isEmpty()) body[QStringLiteral("reason")] = reason;
    sendPost(QStringLiteral("/call/reject"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            const QString state = data.isObject() ? data.toObject().value(QStringLiteral("state")).toString() : QString();
            if (callback) callback(ok, state, err);
        });
}

void OpenMeetingHttpClient::cancelCall(const QString &callId, const QString &reason, ResultCallback<QString> callback) {
    QJsonObject body;
    body[QStringLiteral("callID")] = callId;
    if (!reason.isEmpty()) body[QStringLiteral("reason")] = reason;
    sendPost(QStringLiteral("/call/cancel"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            const QString state = data.isObject() ? data.toObject().value(QStringLiteral("state")).toString() : QString();
            if (callback) callback(ok, state, err);
        });
}

} // namespace OpenMeeting
