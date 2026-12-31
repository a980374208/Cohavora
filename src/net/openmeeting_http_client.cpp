// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "openmeeting_http_client.h"
#include "src/core/net_protocol/openmeeting_protocol.h"
#include "src/net/account_credentials_policy.h"
#include "src/net/service_endpoint_policy.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include <QtCore/QUrl>
#include <QtCore/QDebug>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtCore/qscopeguard.h>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QHostInfo>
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

bool hasControlOrWhitespaceChars(const QString &value) {
    for (const QChar ch : value) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F || ch.isSpace()) {
            return true;
        }
    }
    return false;
}

int effectiveHttpPort(const QUrl &url) {
    const int explicitPort = url.port(-1);
    if (explicitPort != -1) {
        return explicitPort;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https")) return 443;
    if (scheme == QStringLiteral("http")) return 80;
    return -1;
}

bool isBlockedExternalIpv4(quint32 ipv4) noexcept {
    // 0.0.0.0/8 ("This network"), 10.0.0.0/8 (RFC 1918), 100.64.0.0/10 (CGNAT RFC 6598),
    // 127.0.0.0/8 (Loopback), 169.254.0.0/16 (Link-local / Cloud metadata),
    // 172.16.0.0/12 (RFC 1918), 192.0.0.0/24 (IETF), 192.0.2.0/24 (TEST-NET-1),
    // 192.168.0.0/16 (RFC 1918), 198.18.0.0/15 (Benchmarking),
    // 198.51.100.0/24 (TEST-NET-2), 203.0.113.0/24 (TEST-NET-3),
    // 224.0.0.0/4 (Multicast), 240.0.0.0/4 (Reserved / Broadcast).
    return (ipv4 & 0xFF000000u) == 0x00000000u ||
        (ipv4 & 0xFF000000u) == 0x0A000000u ||
        (ipv4 & 0xFFC00000u) == 0x64400000u ||
        (ipv4 & 0xFF000000u) == 0x7F000000u ||
        (ipv4 & 0xFFFF0000u) == 0xA9FE0000u ||
        (ipv4 & 0xFFF00000u) == 0xAC100000u ||
        (ipv4 & 0xFFFFFF00u) == 0xC0000000u ||
        (ipv4 & 0xFFFFFF00u) == 0xC0000200u ||
        (ipv4 & 0xFFFF0000u) == 0xC0A80000u ||
        (ipv4 & 0xFFFE0000u) == 0xC6120000u ||
        (ipv4 & 0xFFFFFF00u) == 0xC6336400u ||
        (ipv4 & 0xFFFFFF00u) == 0xCB007100u ||
        (ipv4 & 0xE0000000u) == 0xE0000000u;
}

bool isBlockedExternalHostAddress(const QHostAddress &addr) {
    if (addr.isNull()) {
        return true;
    }
    if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() ||
        addr.isUniqueLocalUnicast() || !addr.isGlobal()) {
        return true;
    }
    bool ipv4Ok = false;
    const quint32 ipv4 = addr.toIPv4Address(&ipv4Ok);
    if (ipv4Ok) {
        return isBlockedExternalIpv4(ipv4);
    }
    if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
        const Q_IPV6ADDR v6 = addr.toIPv6Address();
        const auto *b = v6.c;
        const auto readU32 = [](const quint8 *p) noexcept -> quint32 {
            return (static_cast<quint32>(p[0]) << 24) |
                (static_cast<quint32>(p[1]) << 16) |
                (static_cast<quint32>(p[2]) << 8) |
                static_cast<quint32>(p[3]);
        };
        // Unspecified / Loopback / IPv4-compatible ::/96
        bool first12Zero = true;
        for (int i = 0; i < 12; ++i) {
            if (b[i] != 0) {
                first12Zero = false;
                break;
            }
        }
        if (first12Zero) {
            return isBlockedExternalIpv4(readU32(b + 12));
        }
        // IPv4-translated ::ffff:0:0:0/96
        if (readU32(b) == 0u && readU32(b + 4) == 0u &&
            b[8] == 0xFFu && b[9] == 0xFFu && b[10] == 0u && b[11] == 0u) {
            return isBlockedExternalIpv4(readU32(b + 12));
        }
        // NAT64 64:ff9b::/96 and 64:ff9b:1::/48
        if (b[0] == 0x00u && b[1] == 0x64u && b[2] == 0xFFu && b[3] == 0x9Bu &&
            b[4] == 0x00u && (b[5] == 0x00u || b[5] == 0x01u)) {
            return true;
        }
        // Discard-only 100::/64
        if (b[0] == 0x01u && b[1] == 0x00u && b[2] == 0u && b[3] == 0u &&
            readU32(b + 4) == 0u) {
            return true;
        }
        // Teredo 2001:0000::/32, Benchmarking 2001:0002::/48, Documentation 2001:db8::/32
        if (b[0] == 0x20u && b[1] == 0x01u) {
            if ((b[2] == 0x00u && b[3] == 0x00u) ||
                (b[2] == 0x00u && b[3] == 0x02u && b[4] == 0x00u && b[5] == 0x00u) ||
                (b[2] == 0x0Du && b[3] == 0xB8u)) {
                return true;
            }
        }
        // 6to4 2002::/16 embeds an IPv4 address in bits 16..47
        if (b[0] == 0x20u && b[1] == 0x02u && isBlockedExternalIpv4(readU32(b + 2))) {
            return true;
        }
        // Documentation 3fff::/20
        if (b[0] == 0x3Fu && (b[1] & 0xF0u) == 0xF0u) {
            return true;
        }
        // Unique Local fc00::/7, Link/Site-Local fe80::/10 & fec0::/10, Multicast ff00::/8
        if ((b[0] & 0xFEu) == 0xFCu ||
            (b[0] == 0xFEu && (b[1] & 0x80u) == 0x80u) ||
            b[0] == 0xFFu) {
            return true;
        }
    }
    return false;
}

bool isAsciiDigit(QChar ch) noexcept {
    return ch >= QLatin1Char('0') && ch <= QLatin1Char('9');
}

bool isAsciiAlpha(QChar ch) noexcept {
    return (ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
        (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'));
}

bool extractRawAuthorityHost(const QString &rawUrl, QString *outRawHost) {
    const qsizetype schemeSep = rawUrl.indexOf(QStringLiteral("://"));
    if (schemeSep <= 0) {
        return false;
    }
    const qsizetype authStart = schemeSep + 3;
    qsizetype authEnd = rawUrl.size();
    for (qsizetype i = authStart; i < rawUrl.size(); ++i) {
        const QChar ch = rawUrl.at(i);
        if (ch == QLatin1Char('/') || ch == QLatin1Char('?') || ch == QLatin1Char('#')) {
            authEnd = i;
            break;
        }
    }
    const QString authority = rawUrl.mid(authStart, authEnd - authStart);
    if (authority.isEmpty() ||
        authority.contains(QLatin1Char('@')) ||
        authority.contains(QLatin1Char('\\')) ||
        authority.contains(QLatin1Char('%'))) {
        return false;
    }
    if (authority.startsWith(QLatin1Char('['))) {
        const qsizetype closeIdx = authority.indexOf(QLatin1Char(']'));
        if (closeIdx <= 1) {
            return false;
        }
        if (closeIdx + 1 < authority.size()) {
            if (authority.at(closeIdx + 1) != QLatin1Char(':') ||
                closeIdx + 2 >= authority.size()) {
                return false;
            }
            for (qsizetype i = closeIdx + 2; i < authority.size(); ++i) {
                if (!isAsciiDigit(authority.at(i))) {
                    return false;
                }
            }
        }
        if (outRawHost) {
            *outRawHost = authority.left(closeIdx + 1);
        }
        return true;
    }
    const qsizetype colonIdx = authority.indexOf(QLatin1Char(':'));
    if (colonIdx >= 0) {
        if (colonIdx == 0 || colonIdx + 1 >= authority.size() ||
            authority.indexOf(QLatin1Char(':'), colonIdx + 1) >= 0) {
            return false;
        }
        for (qsizetype i = colonIdx + 1; i < authority.size(); ++i) {
            if (!isAsciiDigit(authority.at(i))) {
                return false;
            }
        }
        if (outRawHost) {
            *outRawHost = authority.left(colonIdx);
        }
        return true;
    }
    if (outRawHost) {
        *outRawHost = authority;
    }
    return true;
}

bool isCanonicalDecimalIpv4(const QString &host, QHostAddress *outAddr) {
    if (host.isEmpty() || host.startsWith(QLatin1Char('.')) || host.endsWith(QLatin1Char('.'))) {
        return false;
    }
    const QStringList parts = host.split(QLatin1Char('.'), Qt::KeepEmptyParts);
    if (parts.size() != 4) {
        return false;
    }
    quint32 ipv4 = 0;
    for (const QString &part : parts) {
        if (part.isEmpty() || part.size() > 3) {
            return false;
        }
        if (part.size() > 1 && part.at(0) == QLatin1Char('0')) {
            return false; // Reject octal / leading-zero IPv4 notations such as 0177.0.0.1
        }
        quint32 octet = 0;
        for (const QChar ch : part) {
            if (!isAsciiDigit(ch)) {
                return false;
            }
            octet = octet * 10u + static_cast<quint32>(ch.unicode() - '0');
        }
        if (octet > 255u) {
            return false;
        }
        ipv4 = (ipv4 << 8) | octet;
    }
    if (outAddr) {
        *outAddr = QHostAddress(ipv4);
    }
    return true;
}

bool isBlockedSpecialOrReflectionDomain(const QString &normalizedHost) {
    static constexpr QLatin1String kBlockedSuffixes[] = {
        QLatin1String("localhost"),
        QLatin1String("local"),
        QLatin1String("localdomain"),
        QLatin1String("internal"),
        QLatin1String("corp"),
        QLatin1String("home.arpa"),
        QLatin1String("arpa"),
        QLatin1String("lan"),
        QLatin1String("intranet"),
        QLatin1String("private"),
        // Wildcard IP-reflection & local-loopback DNS services:
        QLatin1String("nip.io"),
        QLatin1String("sslip.io"),
        QLatin1String("xip.io"),
        QLatin1String("lvh.me"),
        QLatin1String("localtest.me"),
        QLatin1String("vcap.me"),
        QLatin1String("traefik.me"),
    };
    for (const QLatin1String suffix : kBlockedSuffixes) {
        if (normalizedHost == suffix) {
            return true;
        }
        if (normalizedHost.size() > suffix.size() &&
            normalizedHost.endsWith(suffix) &&
            normalizedHost.at(normalizedHost.size() - suffix.size() - 1) == QLatin1Char('.')) {
            return true;
        }
    }
    return false;
}

bool looksLikeObfuscatedNumericHost(const QString &normalizedHost) {
    if (normalizedHost.isEmpty() ||
        normalizedHost.contains(QLatin1Char(':')) ||
        normalizedHost.startsWith(QLatin1Char('.')) ||
        normalizedHost.contains(QStringLiteral("..")) ||
        !normalizedHost.contains(QLatin1Char('.'))) {
        return true;
    }
    const QStringList labels = normalizedHost.split(QLatin1Char('.'), Qt::KeepEmptyParts);
    if (labels.size() < 2) {
        return true;
    }
    const QString &tld = labels.last();
    if (tld.size() < 2) {
        return true;
    }
    bool allDigits = true;
    bool allAlpha = true;
    for (const QChar ch : tld) {
        if (!isAsciiDigit(ch)) {
            allDigits = false;
        }
        if (!isAsciiAlpha(ch)) {
            allAlpha = false;
        }
    }
    if (allDigits) {
        return true;
    }
    if (!allAlpha && !tld.startsWith(QStringLiteral("xn--"))) {
        return true;
    }
    bool allNumericOrHex = true;
    for (const QString &label : labels) {
        if (label.isEmpty() || label.size() > 63 ||
            label.startsWith(QLatin1Char('-')) || label.endsWith(QLatin1Char('-'))) {
            return true;
        }
        bool ok = false;
        if (label.startsWith(QStringLiteral("0x")) || label.startsWith(QStringLiteral("0X"))) {
            label.mid(2).toULongLong(&ok, 16);
        } else if (label.size() > 1 && label.startsWith(QLatin1Char('0'))) {
            label.toULongLong(&ok, 8);
            if (!ok) label.toULongLong(&ok, 10);
        } else {
            label.toULongLong(&ok, 10);
        }
        if (!ok) {
            allNumericOrHex = false;
        }
    }
    return allNumericOrHex;
}

QString sanitizedNetworkErrorMessage(QNetworkReply::NetworkError netErr, int httpStatus) {
    if (httpStatus == 502) {
        return QCoreApplication::translate(
            "MeetingUI",
            "502 Bad Gateway: The Cohavora business server is unavailable. Check the server process status.");
    }
    if (httpStatus == 504) {
        return QCoreApplication::translate(
            "MeetingUI",
            "504 Gateway Timeout: Check the server's network and load.");
    }
    if (httpStatus == 404 || netErr == QNetworkReply::ContentNotFoundError) {
        return QCoreApplication::translate(
            "MeetingUI",
            "404 Not Found: Check the server's routing configuration.");
    }
    switch (netErr) {
    case QNetworkReply::ConnectionRefusedError:
        return QCoreApplication::translate(
            "MeetingUI",
            "Connection refused. Check the server IP address and port accessibility.");
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
        return QCoreApplication::translate(
            "MeetingUI",
            "Connection timed out. Check your network and firewall or security group settings.");
    case QNetworkReply::RemoteHostClosedError:
        return QCoreApplication::translate(
            "MeetingUI",
            "The server connection was interrupted. Check the HTTPS service.");
    case QNetworkReply::HostNotFoundError:
        return QCoreApplication::translate(
            "MeetingUI",
            "Server hostname could not be resolved. Check the server address.");
    case QNetworkReply::SslHandshakeFailedError:
        return QCoreApplication::translate(
            "MeetingUI",
            "TLS handshake failed. Check the server certificate configuration.");
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyConnectionClosedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
    case QNetworkReply::ProxyAuthenticationRequiredError:
    case QNetworkReply::UnknownProxyError:
        return QCoreApplication::translate(
            "MeetingUI",
            "Proxy connection failed. Check your network proxy settings.");
    default:
        break;
    }
    if (httpStatus >= 400) {
        return QCoreApplication::translate("MeetingUI", "Server returned HTTP %1.").arg(httpStatus);
    }
    return QCoreApplication::translate("MeetingUI", "Network request failed (code %1).")
        .arg(static_cast<int>(netErr));
}

bool isSafeExternalMediaUrl(const QString &rawUrl, bool allowInsecureHttp, QUrl *outUrl) {
    if (rawUrl.isEmpty() || hasControlOrWhitespaceChars(rawUrl)) {
        return false;
    }
    QString rawHost;
    if (!extractRawAuthorityHost(rawUrl, &rawHost)) {
        return false;
    }
    const QUrl extUrl(rawUrl, QUrl::StrictMode);
    if (!extUrl.isValid() || !extUrl.userInfo().isEmpty() ||
        extUrl.authority(QUrl::FullyEncoded).contains(QLatin1Char('@'))) {
        return false;
    }
    const QString scheme = extUrl.scheme().toLower();
    if (scheme == QStringLiteral("https")) {
        // Always permitted when host checks pass.
    } else if (scheme == QStringLiteral("http")) {
        if (!allowInsecureHttp) {
            return false;
        }
    } else {
        return false;
    }
    if (extUrl.port(-1) == 0) {
        return false;
    }
    const QString host = extUrl.host();
    if (host.isEmpty()) {
        return false;
    }

    if (rawHost.startsWith(QLatin1Char('[')) && rawHost.endsWith(QLatin1Char(']'))) {
        const QString rawIpv6 = rawHost.mid(1, rawHost.size() - 2);
        QHostAddress v6Addr;
        if (!v6Addr.setAddress(rawIpv6) ||
            v6Addr.protocol() != QAbstractSocket::IPv6Protocol ||
            isBlockedExternalHostAddress(v6Addr)) {
            return false;
        }
        QString parsedIp = host.trimmed();
        if (parsedIp.startsWith(QLatin1Char('[')) && parsedIp.endsWith(QLatin1Char(']'))) {
            parsedIp = parsedIp.mid(1, parsedIp.size() - 2);
        }
        QHostAddress parsedV6;
        if (!parsedV6.setAddress(parsedIp) || isBlockedExternalHostAddress(parsedV6)) {
            return false;
        }
    } else {
        QHostAddress canonicalV4;
        if (isCanonicalDecimalIpv4(rawHost, &canonicalV4)) {
            if (isBlockedExternalHostAddress(canonicalV4)) {
                return false;
            }
        } else {
            // Non-canonical IPv4 forms (decimal integer 2130706433, octal 0177.0.0.1,
            // hex 0x7f.0.0.1, 2/3-part 127.1, trailing-dot 127.0.0.1., IDN fullwidth dots)
            // are strictly forbidden; only standard public DNS domain names may pass here.
            QString normalizedRaw = rawHost.trimmed().toLower();
            while (normalizedRaw.endsWith(QLatin1Char('.'))) {
                normalizedRaw.chop(1);
            }
            QString normalizedParsed = host.trimmed().toLower();
            while (normalizedParsed.endsWith(QLatin1Char('.'))) {
                normalizedParsed.chop(1);
            }
            if (normalizedRaw.isEmpty() || normalizedParsed.isEmpty()) {
                return false;
            }
            QString aceHost = QString::fromLatin1(QUrl::toAce(normalizedParsed)).trimmed().toLower();
            while (aceHost.endsWith(QLatin1Char('.'))) {
                aceHost.chop(1);
            }
            if (aceHost.isEmpty()) {
                return false;
            }
            QHostAddress ipProbe;
            if (ipProbe.setAddress(normalizedRaw) ||
                ipProbe.setAddress(normalizedParsed) ||
                ipProbe.setAddress(aceHost)) {
                return false;
            }
            if (isBlockedSpecialOrReflectionDomain(normalizedRaw) ||
                isBlockedSpecialOrReflectionDomain(normalizedParsed) ||
                isBlockedSpecialOrReflectionDomain(aceHost)) {
                return false;
            }
            if (looksLikeObfuscatedNumericHost(normalizedRaw) ||
                looksLikeObfuscatedNumericHost(aceHost)) {
                return false;
            }
            for (const QChar ch : aceHost) {
                if (!isAsciiAlpha(ch) && !isAsciiDigit(ch) &&
                    ch != QLatin1Char('.') && ch != QLatin1Char('-')) {
                    return false;
                }
            }
        }
    }

    if (outUrl) {
        *outUrl = extUrl;
    }
    return true;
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
    const auto routeSpec = cohavora::net_protocol::FindHttpRouteSpec(path.toStdString());
    attemptContext->retryable = (routeSpec && routeSpec->retryable_without_response) ||
        cohavora::auth::CanRetryWithoutResponse(path.toStdString());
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
    updateUserProfile(nickname, signature, email, phone, std::nullopt, std::move(callback));
}

void OpenMeetingHttpClient::updateUserProfile(const std::optional<QString> &nickname,
                                              const std::optional<QString> &signature,
                                              const std::optional<QString> &email,
                                              const std::optional<QString> &phone,
                                              const std::optional<QString> &avatarUrl,
                                              ResultCallback<UserProfile> callback) {
    QJsonObject body;
    if (nickname) body[QStringLiteral("nickname")] = *nickname;
    if (signature) body[QStringLiteral("signature")] = *signature;
    if (email) body[QStringLiteral("email")] = *email;
    if (phone) body[QStringLiteral("phone")] = *phone;
    if (avatarUrl) body[QStringLiteral("avatarURL")] = *avatarUrl;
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
    if (request.isIntimate) body[QStringLiteral("isIntimate")] = *request.isIntimate;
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

// -------------------------------------------------------------------------
// 12. Guild / Channel / Voice / DM APIs
// -------------------------------------------------------------------------

void OpenMeetingHttpClient::listJoinedGuilds(
    ResultCallback<std::vector<GuildSnapshot>> callback) {
    sendPost(QStringLiteral("/guild/list_joined"), QJsonObject{},
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, {}, err);
                return;
            }
            if (callback) callback(true, parseJoinedGuildsResponse(data), err);
        });
}

void OpenMeetingHttpClient::createGuild(
    const CreateGuildRequest &request,
    ResultCallback<GuildSnapshot> callback) {
    QJsonObject body;
    body[QStringLiteral("name")] = request.name;
    body[QStringLiteral("templateKey")] = request.templateKey.trimmed().isEmpty()
        ? QStringLiteral("free")
        : request.templateKey.trimmed();
    if (!request.iconText.isEmpty()) body[QStringLiteral("iconText")] = request.iconText;
    if (!request.iconColor.isEmpty()) body[QStringLiteral("iconColor")] = request.iconColor;
    if (!request.iconUrl.isEmpty()) body[QStringLiteral("iconUrl")] = request.iconUrl;
    if (!request.regionTag.isEmpty()) body[QStringLiteral("regionTag")] = request.regionTag;
    if (request.inviteOnly) body[QStringLiteral("inviteOnly")] = true;
    sendPost(QStringLiteral("/guild/create"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildSnapshot{}, err);
                return;
            }
            if (callback) callback(true, parseSingleGuildResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::joinGuildByInvite(
    const QString &inviteCode,
    ResultCallback<GuildSnapshot> callback) {
    QJsonObject body;
    body[QStringLiteral("codeOrGuildId")] = inviteCode.trimmed();
    sendPost(QStringLiteral("/guild/join_by_invite"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildSnapshot{}, err);
                return;
            }
            if (callback) callback(true, parseSingleGuildResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::leaveGuild(
    const QString &guildId,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = guildId;
    sendPost(QStringLiteral("/guild/leave"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::updateGuild(
    const UpdateGuildRequest &request,
    ResultCallback<GuildSnapshot> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (request.name) body[QStringLiteral("name")] = *request.name;
    if (request.iconText) body[QStringLiteral("iconText")] = *request.iconText;
    if (request.iconColor) body[QStringLiteral("iconColor")] = *request.iconColor;
    if (request.iconUrl) body[QStringLiteral("iconUrl")] = *request.iconUrl;
    if (request.description) body[QStringLiteral("description")] = *request.description;
    if (request.regionTag) body[QStringLiteral("regionTag")] = *request.regionTag;
    if (request.inviteOnly.has_value()) body[QStringLiteral("inviteOnly")] = *request.inviteOnly;
    sendPost(QStringLiteral("/guild/update"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildSnapshot{}, err);
                return;
            }
            if (callback) callback(true, parseSingleGuildResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::deleteGuild(
    const QString &guildId,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = guildId;
    sendPost(QStringLiteral("/guild/delete"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::kickGuildMember(
    const KickGuildMemberRequest &request,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("targetUserId")] = request.targetUserId;
    sendPost(QStringLiteral("/guild/kick_member"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::createGuildInvite(
    const CreateGuildInviteRequest &request,
    ResultCallback<GuildInviteResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.channelId.trimmed().isEmpty()) {
        body[QStringLiteral("channelId")] = request.channelId.trimmed();
    }
    sendPost(QStringLiteral("/guild/create_invite"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildInviteResponse{}, err);
                return;
            }
            if (callback) callback(true, parseGuildInviteResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::listGuildMembers(
    const GuildListMembersRequest &request,
    ResultCallback<GuildListMembersResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    sendPost(QStringLiteral("/guild/list_members"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildListMembersResponse{}, err);
                return;
            }
            if (callback) callback(true, parseGuildListMembersResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::updateGuildMemberRoles(
    const UpdateGuildMemberRolesRequest &request,
    ResultCallback<GuildMember> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("targetUserId")] = request.targetUserId;
    QJsonArray roleArr;
    for (const auto &r : request.roleIds) roleArr.append(r);
    body[QStringLiteral("roleIds")] = roleArr;
    sendPost(QStringLiteral("/guild/update_member_roles"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, GuildMember{}, err);
                return;
            }
            GuildMember parsed;
            if (data.isObject()) {
                const QJsonObject obj = data.toObject();
                parsed = obj.value(QStringLiteral("member")).isObject()
                    ? parseGuildMember(obj.value(QStringLiteral("member")).toObject())
                    : parseGuildMember(obj);
            }
            if (callback) callback(true, parsed, err);
        });
}

void OpenMeetingHttpClient::upsertGuildRole(
    const UpsertGuildRoleRequest &request,
    ResultCallback<UpsertGuildRoleResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.roleId.trimmed().isEmpty()) {
        body[QStringLiteral("roleId")] = request.roleId.trimmed();
    }
    body[QStringLiteral("name")] = request.name;
    body[QStringLiteral("description")] = request.description;
    body[QStringLiteral("colorHex")] = request.colorHex;
    body[QStringLiteral("permissions")] = static_cast<double>(request.permissions);
    body[QStringLiteral("hoist")] = request.hoist;
    body[QStringLiteral("mentionable")] = request.mentionable;
    sendPost(QStringLiteral("/guild/upsert_role"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, UpsertGuildRoleResponse{}, err);
                return;
            }
            if (callback) callback(true, parseUpsertGuildRoleResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::deleteGuildRole(
    const DeleteGuildRoleRequest &request,
    ResultCallback<DeleteGuildRoleResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("roleId")] = request.roleId;
    sendPost(QStringLiteral("/guild/delete_role"), body,
        [callback, guildId = request.guildId, roleId = request.roleId](
            bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, DeleteGuildRoleResponse{}, err);
                return;
            }
            DeleteGuildRoleResponse resp;
            if (data.isObject()) {
                resp = parseDeleteGuildRoleResponse(data.toObject());
            } else {
                resp.guildId = guildId;
                resp.roleId = roleId;
            }
            if (callback) callback(true, resp, err);
        });
}

void OpenMeetingHttpClient::listGuildBans(
    const ListGuildBansRequest &request,
    ResultCallback<ListGuildBansResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.keyword.trimmed().isEmpty()) {
        body[QStringLiteral("keyword")] = request.keyword.trimmed();
    }
    sendPost(QStringLiteral("/guild/list_bans"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ListGuildBansResponse{}, err);
                return;
            }
            if (callback) callback(true, parseListGuildBansResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::banGuildMember(
    const BanGuildMemberRequest &request,
    ResultCallback<GuildBan> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("targetUserId")] = request.targetUserId.trimmed();
    if (!request.reason.trimmed().isEmpty()) {
        body[QStringLiteral("reason")] = request.reason.trimmed();
    }
    sendPost(QStringLiteral("/guild/ban_member"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, GuildBan{}, err);
                return;
            }
            GuildBan ban;
            if (data.isObject()) {
                ban = parseSingleGuildBanResponse(data.toObject());
            }
            if (callback) callback(true, ban, err);
        });
}

void OpenMeetingHttpClient::unbanGuildMember(
    const UnbanGuildMemberRequest &request,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("targetUserId")] = request.targetUserId.trimmed();
    sendPost(QStringLiteral("/guild/unban_member"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::kickGuildVoiceMember(
    const KickVoiceMemberRequest &request,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("targetUserId")] = request.targetUserId;
    sendPost(QStringLiteral("/guild/kick_voice_member"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::createGuildChannel(
    const CreateGuildChannelRequest &request,
    ResultCallback<GuildChannel> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.parentId.isEmpty()) body[QStringLiteral("parentId")] = request.parentId;
    body[QStringLiteral("kind")] = request.kind;
    body[QStringLiteral("name")] = request.name;
    if (!request.topic.isEmpty()) body[QStringLiteral("topic")] = request.topic;
    body[QStringLiteral("userLimit")] = request.userLimit;
    body[QStringLiteral("bitrateKbps")] = request.bitrateKbps;
    if (request.defaultCollapsed) body[QStringLiteral("defaultCollapsed")] = true;
    if (request.kind == QStringLiteral("voice") && request.exposeVoicePresence) {
        body[QStringLiteral("exposeVoicePresence")] = true;
    }
    if (!request.password.trimmed().isEmpty()) body[QStringLiteral("password")] = request.password.trimmed();
    if (!request.overwrites.empty()) {
        QJsonArray ovArr;
        for (const auto &ov : request.overwrites) {
            QJsonObject o;
            o[QStringLiteral("targetType")] = ov.targetType;
            o[QStringLiteral("targetId")] = ov.targetId;
            o[QStringLiteral("allow")] = static_cast<double>(ov.allow);
            o[QStringLiteral("deny")] = static_cast<double>(ov.deny);
            ovArr.append(o);
        }
        body[QStringLiteral("overwrites")] = ovArr;
    }
    sendPost(QStringLiteral("/guild/create_channel"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, GuildChannel{}, err);
                return;
            }
            if (callback) callback(true, parseSingleChannelResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::updateGuildChannel(
    const UpdateGuildChannelRequest &request,
    ResultCallback<GuildChannel> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    if (request.parentId) body[QStringLiteral("parentId")] = *request.parentId;
    if (request.name) body[QStringLiteral("name")] = *request.name;
    if (request.topic) body[QStringLiteral("topic")] = *request.topic;
    if (request.position) body[QStringLiteral("position")] = *request.position;
    if (request.userLimit) body[QStringLiteral("userLimit")] = *request.userLimit;
    if (request.bitrateKbps) body[QStringLiteral("bitrateKbps")] = *request.bitrateKbps;
    if (request.defaultCollapsed) body[QStringLiteral("defaultCollapsed")] = *request.defaultCollapsed;
    if (request.exposeVoicePresence.has_value()) {
        body[QStringLiteral("exposeVoicePresence")] = *request.exposeVoicePresence;
    }
    if (request.password) body[QStringLiteral("password")] = *request.password;
    if (request.overwrites) {
        QJsonArray ovArr;
        for (const auto &ov : *request.overwrites) {
            QJsonObject o;
            o[QStringLiteral("targetType")] = ov.targetType;
            o[QStringLiteral("targetId")] = ov.targetId;
            o[QStringLiteral("allow")] = static_cast<double>(ov.allow);
            o[QStringLiteral("deny")] = static_cast<double>(ov.deny);
            ovArr.append(o);
        }
        body[QStringLiteral("overwrites")] = ovArr;
    }
    sendPost(QStringLiteral("/guild/update_channel"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, GuildChannel{}, err);
                return;
            }
            const GuildChannel ch = data.isObject()
                ? parseSingleChannelResponse(data.toObject())
                : GuildChannel{};
            if (callback) callback(true, ch, err);
        });
}

void OpenMeetingHttpClient::deleteGuildChannel(
    const QString &guildId,
    const QString &channelId,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = guildId;
    body[QStringLiteral("channelId")] = channelId;
    sendPost(QStringLiteral("/guild/delete_channel"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::setGuildPreference(
    const SetGuildPrefRequest &request,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.channelId.isEmpty()) body[QStringLiteral("channelId")] = request.channelId;
    if (request.muteDurationMinutes) body[QStringLiteral("muteDurationMinutes")] = *request.muteDurationMinutes;
    if (request.allowDirectMessages) body[QStringLiteral("allowDirectMessages")] = *request.allowDirectMessages;
    if (request.suppressEveryone) body[QStringLiteral("suppressEveryone")] = *request.suppressEveryone;
    if (request.nickname) body[QStringLiteral("nickname")] = *request.nickname;
    if (request.followed) body[QStringLiteral("followed")] = *request.followed;
    if (request.collapsed) body[QStringLiteral("collapsed")] = *request.collapsed;
    if (request.markReadSeq) body[QStringLiteral("markReadSeq")] = static_cast<double>(*request.markReadSeq);
    sendPost(QStringLiteral("/guild/set_pref"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::joinGuildVoice(
    const JoinGuildVoiceRequest &request,
    ResultCallback<JoinGuildVoiceResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("selfMuted")] = request.selfMuted;
    body[QStringLiteral("selfDeafened")] = request.selfDeafened;
    if (!request.password.trimmed().isEmpty()) {
        body[QStringLiteral("password")] = request.password.trimmed();
    }
    sendPost(QStringLiteral("/guild/join_voice"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, JoinGuildVoiceResponse{}, err);
                return;
            }
            if (callback) callback(true, parseJoinGuildVoiceResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::updateGuildVoiceState(
    const UpdateGuildVoiceStateRequest &request,
    ResultCallback<VoiceMemberState> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("selfMuted")] = request.selfMuted;
    body[QStringLiteral("selfDeafened")] = request.selfDeafened;
    body[QStringLiteral("screenSharing")] = request.screenSharing;
    body[QStringLiteral("shareTitle")] = request.shareTitle;
    body[QStringLiteral("cameraOn")] = request.cameraOn;
    sendPost(QStringLiteral("/guild/update_voice_state"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, VoiceMemberState{}, err);
                return;
            }
            const VoiceMemberState st = data.isObject()
                ? parseSingleVoiceStateResponse(data.toObject())
                : VoiceMemberState{};
            if (callback) callback(true, st, err);
        });
}

void OpenMeetingHttpClient::leaveGuildVoice(
    const QString &guildId,
    const QString &channelId,
    ResultCallback<bool> callback,
    HttpRequestContext context) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = guildId;
    if (!channelId.isEmpty()) body[QStringLiteral("channelId")] = channelId;
    sendPost(QStringLiteral("/guild/leave_voice"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        }, true, std::move(context));
}

void OpenMeetingHttpClient::getChannelMessageHistory(
    const ChannelMessageHistoryRequest &request,
    ResultCallback<ChannelMessageHistoryResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    if (request.beforeSeq > 0) body[QStringLiteral("beforeSeq")] = static_cast<double>(request.beforeSeq);
    body[QStringLiteral("limit")] = request.limit > 0 ? request.limit : 50;
    if (request.pinnedOnly) body[QStringLiteral("pinnedOnly")] = true;
    if (!request.password.trimmed().isEmpty()) {
        body[QStringLiteral("password")] = request.password.trimmed();
    }
    sendPost(QStringLiteral("/channel_msg/history"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ChannelMessageHistoryResponse{}, err);
                return;
            }
            if (callback) callback(true, parseChannelMessageHistoryResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::searchChannelMessages(
    const ChannelMessageSearchRequest &request,
    ResultCallback<ChannelMessageSearchResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    if (!request.channelId.isEmpty()) body[QStringLiteral("channelId")] = request.channelId;
    if (!request.keyword.isEmpty()) body[QStringLiteral("keyword")] = request.keyword;
    body[QStringLiteral("limit")] = request.limit > 0 ? request.limit : 50;
    if (!request.password.trimmed().isEmpty()) {
        body[QStringLiteral("password")] = request.password.trimmed();
    }
    sendPost(QStringLiteral("/channel_msg/search"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ChannelMessageSearchResponse{}, err);
                return;
            }
            if (callback) callback(true, parseChannelMessageSearchResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::sendChannelMessage(
    const SendChannelMessageRequest &request,
    ResultCallback<ChannelMessage> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("kind")] = request.kind.isEmpty() ? QStringLiteral("text") : request.kind;
    body[QStringLiteral("content")] = request.content;
    if (!request.imageUrl.isEmpty()) body[QStringLiteral("imageUrl")] = request.imageUrl;
    if (request.imageWidth > 0) body[QStringLiteral("imageWidth")] = request.imageWidth;
    if (request.imageHeight > 0) body[QStringLiteral("imageHeight")] = request.imageHeight;
    if (!request.inviteChannelId.isEmpty()) body[QStringLiteral("inviteChannelId")] = request.inviteChannelId;
    if (!request.replyToId.isEmpty()) body[QStringLiteral("replyToId")] = request.replyToId;
    if (!request.mentions.isEmpty()) {
        QJsonArray mentionsArr;
        for (const auto &m : request.mentions) mentionsArr.append(m);
        body[QStringLiteral("mentions")] = mentionsArr;
    }
    if (!request.clientMsgId.isEmpty()) body[QStringLiteral("clientMsgId")] = request.clientMsgId;
    if (!request.password.trimmed().isEmpty()) {
        body[QStringLiteral("password")] = request.password.trimmed();
    }
    sendPost(QStringLiteral("/channel_msg/send"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, ChannelMessage{}, err);
                return;
            }
            if (callback) callback(true, parseSingleChannelMessageResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::reactChannelMessage(
    const ReactChannelMessageRequest &request,
    ResultCallback<ChannelMessage> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("messageId")] = request.messageId;
    body[QStringLiteral("emoji")] = request.emoji;
    body.insert(QStringLiteral("add"), request.add);
    if (!request.password.trimmed().isEmpty()) {
        body[QStringLiteral("password")] = request.password.trimmed();
    }
    sendPost(QStringLiteral("/channel_msg/react"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, ChannelMessage{}, err);
                return;
            }
            const ChannelMessage msg = data.isObject()
                ? parseSingleChannelMessageResponse(data.toObject())
                : ChannelMessage{};
            if (callback) callback(true, msg, err);
        });
}

void OpenMeetingHttpClient::pinChannelMessage(
    const PinChannelMessageRequest &request,
    ResultCallback<ChannelMessage> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("messageId")] = request.messageId;
    body[QStringLiteral("pinned")] = request.pinned;
    sendPost(QStringLiteral("/channel_msg/pin"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, ChannelMessage{}, err);
                return;
            }
            const ChannelMessage msg = data.isObject()
                ? parseSingleChannelMessageResponse(data.toObject())
                : ChannelMessage{};
            if (callback) callback(true, msg, err);
        });
}

void OpenMeetingHttpClient::deleteChannelMessage(
    const DeleteChannelMessageRequest &request,
    ResultCallback<bool> callback) {
    QJsonObject body;
    body[QStringLiteral("guildId")] = request.guildId;
    body[QStringLiteral("channelId")] = request.channelId;
    body[QStringLiteral("messageId")] = request.messageId;
    sendPost(QStringLiteral("/channel_msg/delete"), body,
        [callback](bool ok, const QJsonValue &, const HttpError &err) {
            if (callback) callback(ok, ok, err);
        });
}

void OpenMeetingHttpClient::listDmThreads(
    ResultCallback<std::vector<DmThread>> callback) {
    sendPost(QStringLiteral("/dm/list_threads"), QJsonObject{},
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok) {
                if (callback) callback(false, {}, err);
                return;
            }
            if (callback) callback(true, parseDmThreadListResponse(data), err);
        });
}

void OpenMeetingHttpClient::openDmThread(
    const QString &peerUserId,
    ResultCallback<DmThread> callback) {
    openDmThread(peerUserId, std::nullopt, std::move(callback));
}

void OpenMeetingHttpClient::openDmThread(
    const QString &peerUserId,
    std::optional<qint64> markReadSeq,
    ResultCallback<DmThread> callback) {
    QJsonObject body;
    body[QStringLiteral("peerUserId")] = peerUserId;
    if (markReadSeq && *markReadSeq > 0) {
        body[QStringLiteral("markReadSeq")] = static_cast<double>(*markReadSeq);
    }
    sendPost(QStringLiteral("/dm/open_thread"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, DmThread{}, err);
                return;
            }
            if (callback) callback(true, parseSingleDmThreadResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::getDmHistory(
    const DmHistoryRequest &request,
    ResultCallback<DmHistoryResponse> callback) {
    QJsonObject body;
    body[QStringLiteral("threadId")] = request.threadId;
    if (request.beforeSeq > 0) body[QStringLiteral("beforeSeq")] = static_cast<double>(request.beforeSeq);
    body[QStringLiteral("limit")] = request.limit > 0 ? request.limit : 50;
    sendPost(QStringLiteral("/dm/history"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, DmHistoryResponse{}, err);
                return;
            }
            if (callback) callback(true, parseDmHistoryResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::sendDmMessageWithThread(
    const SendDmMessageRequest &request,
    ResultCallback<SendDmMessageResponse> callback) {
    QJsonObject body;
    if (!request.threadId.isEmpty()) body[QStringLiteral("threadId")] = request.threadId;
    if (!request.peerUserId.isEmpty()) body[QStringLiteral("peerUserId")] = request.peerUserId;
    body[QStringLiteral("kind")] = request.kind.isEmpty() ? QStringLiteral("text") : request.kind;
    body[QStringLiteral("content")] = request.content;
    if (!request.imageUrl.isEmpty()) body[QStringLiteral("imageUrl")] = request.imageUrl;
    if (request.imageWidth > 0) body[QStringLiteral("imageWidth")] = request.imageWidth;
    if (request.imageHeight > 0) body[QStringLiteral("imageHeight")] = request.imageHeight;
    if (!request.inviteGuildId.isEmpty()) body[QStringLiteral("inviteGuildId")] = request.inviteGuildId;
    if (!request.inviteChannelId.isEmpty()) body[QStringLiteral("inviteChannelId")] = request.inviteChannelId;
    if (!request.inviteChannelName.isEmpty()) body[QStringLiteral("inviteChannelName")] = request.inviteChannelName;
    if (!request.replyToId.isEmpty()) body[QStringLiteral("replyToId")] = request.replyToId;
    if (!request.clientMsgId.isEmpty()) body[QStringLiteral("clientMsgId")] = request.clientMsgId;
    sendPost(QStringLiteral("/dm/send"), body,
        [callback](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, SendDmMessageResponse{}, err);
                return;
            }
            if (callback) callback(true, parseSendDmMessageResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::sendDmMessage(
    const SendDmMessageRequest &request,
    ResultCallback<DmMessage> callback) {
    sendDmMessageWithThread(
        request,
        [callback = std::move(callback)](
            bool ok,
            const SendDmMessageResponse &resp,
            const HttpError &err) {
            if (callback) callback(ok, ok ? resp.message : DmMessage{}, err);
        });
}

void OpenMeetingHttpClient::uploadMedia(
    const QByteArray &rawBytes,
    const QString &mimeType,
    int width,
    int height,
    ResultCallback<UploadedMediaInfo> callback) {
    constexpr qint64 kMaxUploadBytes = 4 * 1024 * 1024;
    if (rawBytes.isEmpty() || rawBytes.size() > kMaxUploadBytes) {
        HttpError err;
        err.code = static_cast<int>(ErrorCode::UnknownError);
        err.failureLayer = HttpFailureLayer::Policy;
        err.message = rawBytes.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Image data is empty.")
            : QCoreApplication::translate("MeetingUI", "Image exceeds the 4 MB upload limit.");
        QTimer::singleShot(0, this, [callback = std::move(callback), err]() {
            if (callback) callback(false, UploadedMediaInfo{}, err);
        });
        return;
    }
    QJsonObject body;
    body[QStringLiteral("dataBase64")] = QString::fromLatin1(rawBytes.toBase64());
    body[QStringLiteral("mimeType")] = mimeType.trimmed().isEmpty()
        ? QStringLiteral("image/png")
        : mimeType.trimmed();
    if (width > 0) body[QStringLiteral("width")] = width;
    if (height > 0) body[QStringLiteral("height")] = height;
    sendPost(QStringLiteral("/media/upload"), body,
        [callback = std::move(callback)](bool ok, const QJsonValue &data, const HttpError &err) {
            if (!ok || !data.isObject()) {
                if (callback) callback(false, UploadedMediaInfo{}, err);
                return;
            }
            if (callback) callback(true, parseUploadedMediaResponse(data.toObject()), err);
        });
}

void OpenMeetingHttpClient::downloadMediaBytes(
    const QString &urlOrPath,
    ResultCallback<QByteArray> callback) {
    const QString trimmed = urlOrPath.trimmed();
    const auto basePolicy = evaluateServiceEndpoint(_baseUrl);
    const QUrl baseUrl(basePolicy.canonicalUrl, QUrl::StrictMode);

    bool sameOrigin = false;
    bool allowed = false;
    QUrl targetUrl;

    if (!trimmed.isEmpty() && !hasControlOrWhitespaceChars(trimmed)) {
        const bool isRelativeMediaPath =
            trimmed.startsWith(QStringLiteral("/media/")) &&
            !trimmed.contains(QStringLiteral("..")) &&
            !trimmed.contains(QStringLiteral("//")) &&
            !trimmed.contains(QLatin1Char('?')) &&
            !trimmed.contains(QLatin1Char('#')) &&
            !trimmed.contains(QLatin1Char('\\'));

        if (isRelativeMediaPath) {
            if (basePolicy.requestAllowed()) {
                const QString fullUrl = basePolicy.canonicalUrl + trimmed;
                const auto requestPolicy = evaluateServiceEndpoint(fullUrl);
                const QUrl candidateUrl(requestPolicy.canonicalUrl, QUrl::StrictMode);
                if (requestPolicy.requestAllowed() && candidateUrl.isValid() &&
                    baseUrl.scheme() == candidateUrl.scheme() &&
                    baseUrl.host() == candidateUrl.host() &&
                    effectiveHttpPort(baseUrl) == effectiveHttpPort(candidateUrl)) {
                    sameOrigin = true;
                    allowed = true;
                    targetUrl = candidateUrl;
                }
            }
        } else if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
                   trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
            const QUrl parsedUrl(trimmed, QUrl::StrictMode);
            if (parsedUrl.isValid() && parsedUrl.userInfo().isEmpty() &&
                !parsedUrl.authority(QUrl::FullyEncoded).contains(QLatin1Char('@')) &&
                !parsedUrl.host().isEmpty()) {
                const bool matchesBaseOrigin =
                    basePolicy.requestAllowed() && baseUrl.isValid() &&
                    parsedUrl.scheme().compare(baseUrl.scheme(), Qt::CaseInsensitive) == 0 &&
                    parsedUrl.host().compare(baseUrl.host(), Qt::CaseInsensitive) == 0 &&
                    effectiveHttpPort(parsedUrl) == effectiveHttpPort(baseUrl);
                if (matchesBaseOrigin) {
                    const auto requestPolicy = evaluateServiceEndpoint(trimmed);
                    const QUrl candidateUrl(requestPolicy.canonicalUrl, QUrl::StrictMode);
                    if (requestPolicy.requestAllowed() && candidateUrl.isValid() &&
                        baseUrl.scheme() == candidateUrl.scheme() &&
                        baseUrl.host() == candidateUrl.host() &&
                        effectiveHttpPort(baseUrl) == effectiveHttpPort(candidateUrl)) {
                        sameOrigin = true;
                        allowed = true;
                        targetUrl = candidateUrl;
                    }
                } else {
                    QUrl extUrl;
                    if (isSafeExternalMediaUrl(trimmed, isDebugHttpTransportEnabled(), &extUrl)) {
                        sameOrigin = false;
                        allowed = true;
                        targetUrl = extUrl;
                    }
                }
            }
        }
    }

    const bool tlsAvailable =
        targetUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0 ||
        QSslSocket::supportsSsl();
    if (!allowed || !tlsAvailable) {
        HttpError err;
        err.code = static_cast<int>(ErrorCode::InvalidServiceUrl);
        err.failureLayer = HttpFailureLayer::Policy;
        err.message = QCoreApplication::translate("MeetingUI", "The media URL is not allowed.");
        QTimer::singleShot(0, this, [callback = std::move(callback), err]() {
            if (callback) callback(false, QByteArray{}, err);
        });
        return;
    }

    const QPointer<OpenMeetingHttpClient> self(this);
    const quint64 expectedRev = _authRevision;
    const quint64 expectedStateRev = _authStateRevision;
    const QString service = _baseUrl;
    const auto isCurrent = [self, expectedRev, expectedStateRev, service]() {
        return self &&
            self->_authRevision == expectedRev &&
            self->_authStateRevision == expectedStateRev &&
            self->_baseUrl == service;
    };

    auto issueGetRequest = [this, self, targetUrl, sameOrigin, isCurrent](
                               ResultCallback<QByteArray> done) {
        if (!isCurrent()) {
            if (done) done(false, QByteArray{}, supersededRequest());
            return;
        }

        QNetworkRequest request{targetUrl};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        if (targetUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0) {
            auto ssl = request.sslConfiguration();
            ssl.setPeerVerifyMode(QSslSocket::VerifyPeer);
            request.setSslConfiguration(ssl);
        }
        if (sameOrigin && !_token.isEmpty()) {
            request.setRawHeader("token", _token.toUtf8());
        }
        if (_transferTimeoutMs > 0) {
            request.setTransferTimeout(_transferTimeoutMs);
        }

        ++_inFlightRequests;
        QNetworkReply *reply = _nam->get(request);
        constexpr qint64 kMaxMediaBytes = 4 * 1024 * 1024;
        auto buffer = std::make_shared<QByteArray>();
        auto tooLarge = std::make_shared<bool>(false);
        auto redirectBlocked = std::make_shared<bool>(false);
        const auto drainBounded = [reply, buffer, tooLarge]() {
            if (*tooLarge) return;
            while (reply->bytesAvailable() > 0) {
                const qint64 remaining = kMaxMediaBytes - buffer->size();
                if (remaining <= 0) {
                    *tooLarge = true;
                    buffer->clear();
                    buffer->squeeze();
                    reply->abort();
                    return;
                }
                const QByteArray chunk = reply->read(remaining + 1);
                if (chunk.isEmpty()) break;
                if (chunk.size() > remaining) {
                    *tooLarge = true;
                    buffer->clear();
                    buffer->squeeze();
                    reply->abort();
                    return;
                }
                buffer->append(chunk);
            }
        };
        connect(reply, &QNetworkReply::redirected, this,
                [reply, isCurrent, redirectBlocked](const QUrl &) {
            if (!isCurrent()) {
                reply->abort();
                return;
            }
            *redirectBlocked = true;
            reply->abort();
        });
        connect(reply, &QNetworkReply::readyRead, this, drainBounded);
        connect(reply, &QNetworkReply::finished, this,
                [self, reply, isCurrent, drainBounded, buffer, tooLarge, redirectBlocked,
                 done = std::move(done)]() {
            reply->deleteLater();
            if (!self) return;
            if (self->_inFlightRequests > 0) {
                --self->_inFlightRequests;
            }
            self->_lastNetworkActivityAt = std::chrono::steady_clock::now();
            self->_hasNetworkActivity = true;
            drainBounded();
            if (!isCurrent()) {
                if (done) done(false, QByteArray{}, supersededRequest());
                return;
            }
            const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (*tooLarge) {
                HttpError err;
                err.httpStatus = httpStatus;
                err.networkError = static_cast<int>(reply->error());
                err.code = static_cast<int>(ErrorCode::NetworkError);
                err.failureLayer = HttpFailureLayer::Http;
                err.message = QCoreApplication::translate("MeetingUI", "Media response exceeds size limit.");
                if (done) done(false, QByteArray{}, err);
                return;
            }
            if (*redirectBlocked || (httpStatus >= 300 && httpStatus < 400)) {
                HttpError err;
                err.httpStatus = httpStatus;
                err.networkError = static_cast<int>(reply->error());
                err.code = static_cast<int>(ErrorCode::RedirectRejected);
                err.failureLayer = HttpFailureLayer::Http;
                err.message = QCoreApplication::translate("MeetingUI", "Media redirects are not allowed.");
                if (done) done(false, QByteArray{}, err);
                return;
            }
            if (reply->error() != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
                HttpError err;
                err.httpStatus = httpStatus;
                err.networkError = static_cast<int>(reply->error());
                err.code = static_cast<int>(ErrorCode::NetworkError);
                err.failureLayer = (httpStatus >= 400) ? HttpFailureLayer::Http : HttpFailureLayer::Network;
                err.message = sanitizedNetworkErrorMessage(reply->error(), httpStatus);
                if (done) done(false, QByteArray{}, err);
                return;
            }
            if (done) done(true, *buffer, HttpError{});
        });
    };

    if (!sameOrigin) {
        QString ipCandidate = targetUrl.host().trimmed();
        if (ipCandidate.startsWith(QLatin1Char('[')) && ipCandidate.endsWith(QLatin1Char(']'))) {
            ipCandidate = ipCandidate.mid(1, ipCandidate.size() - 2);
        }
        QHostAddress literalAddr;
        if (!literalAddr.setAddress(ipCandidate)) {
            auto onResolved = [self, isCurrent, issueGetRequest = std::move(issueGetRequest),
                               callback = std::move(callback)](
                                  bool dnsOk, const QList<QHostAddress> &addresses) mutable {
                if (!self) return;
                if (!isCurrent()) {
                    if (callback) callback(false, QByteArray{}, supersededRequest());
                    return;
                }
                if (!dnsOk || addresses.isEmpty()) {
                    HttpError err;
                    err.code = static_cast<int>(ErrorCode::NetworkError);
                    err.networkError = static_cast<int>(QNetworkReply::HostNotFoundError);
                    err.failureLayer = HttpFailureLayer::Network;
                    err.message = sanitizedNetworkErrorMessage(QNetworkReply::HostNotFoundError, 0);
                    if (callback) callback(false, QByteArray{}, err);
                    return;
                }
                for (const QHostAddress &resolved : addresses) {
                    if (isBlockedExternalHostAddress(resolved)) {
                        HttpError err;
                        err.code = static_cast<int>(ErrorCode::InvalidServiceUrl);
                        err.failureLayer = HttpFailureLayer::Policy;
                        err.message = QCoreApplication::translate("MeetingUI", "The media URL is not allowed.");
                        if (callback) callback(false, QByteArray{}, err);
                        return;
                    }
                }
                issueGetRequest(std::move(callback));
            };

            if (_externalHostResolver) {
                _externalHostResolver(targetUrl.host(), std::move(onResolved));
                return;
            }

            auto finishedFlag = std::make_shared<bool>(false);
            auto lookupIdHolder = std::make_shared<int>(-1);
            auto sharedCallback = std::make_shared<ResultCallback<QByteArray>>(std::move(callback));
            auto sharedIssue = std::make_shared<decltype(issueGetRequest)>(std::move(issueGetRequest));
            if (_transferTimeoutMs > 0) {
                QTimer::singleShot(_transferTimeoutMs, this,
                                   [self, isCurrent, finishedFlag, lookupIdHolder, sharedCallback]() {
                    if (!self || *finishedFlag) return;
                    *finishedFlag = true;
                    if (*lookupIdHolder >= 0) {
                        QHostInfo::abortHostLookup(*lookupIdHolder);
                    }
                    if (!isCurrent()) {
                        if (*sharedCallback) (*sharedCallback)(false, QByteArray{}, supersededRequest());
                        return;
                    }
                    HttpError err;
                    err.code = static_cast<int>(ErrorCode::NetworkError);
                    err.networkError = static_cast<int>(QNetworkReply::TimeoutError);
                    err.failureLayer = HttpFailureLayer::Network;
                    err.message = sanitizedNetworkErrorMessage(QNetworkReply::TimeoutError, 0);
                    if (*sharedCallback) (*sharedCallback)(false, QByteArray{}, err);
                });
            }
            *lookupIdHolder = QHostInfo::lookupHost(
                targetUrl.host(),
                this,
                [self, isCurrent, finishedFlag, sharedCallback, sharedIssue](const QHostInfo &info) {
                    if (!self || *finishedFlag) return;
                    *finishedFlag = true;
                    if (!isCurrent()) {
                        if (*sharedCallback) (*sharedCallback)(false, QByteArray{}, supersededRequest());
                        return;
                    }
                    if (info.error() != QHostInfo::NoError || info.addresses().isEmpty()) {
                        HttpError err;
                        err.code = static_cast<int>(ErrorCode::NetworkError);
                        err.networkError = static_cast<int>(QNetworkReply::HostNotFoundError);
                        err.failureLayer = HttpFailureLayer::Network;
                        err.message = sanitizedNetworkErrorMessage(QNetworkReply::HostNotFoundError, 0);
                        if (*sharedCallback) (*sharedCallback)(false, QByteArray{}, err);
                        return;
                    }
                    for (const QHostAddress &resolved : info.addresses()) {
                        if (isBlockedExternalHostAddress(resolved)) {
                            HttpError err;
                            err.code = static_cast<int>(ErrorCode::InvalidServiceUrl);
                            err.failureLayer = HttpFailureLayer::Policy;
                            err.message = QCoreApplication::translate("MeetingUI", "The media URL is not allowed.");
                            if (*sharedCallback) (*sharedCallback)(false, QByteArray{}, err);
                            return;
                        }
                    }
                    (*sharedIssue)(std::move(*sharedCallback));
                });
            return;
        }
    }

    issueGetRequest(std::move(callback));
}

} // namespace OpenMeeting
